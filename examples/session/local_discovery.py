"""POSIX local service discovery; never print or persist bearer credentials."""

import errno
import json
import os
import re
import stat


def directory():
    path = os.environ.get("GRAFITE_RUNTIME_DIR")
    if path is None:
        return "/tmp/grafite-{}".format(os.geteuid())
    if len(path) < 2 or not path.startswith("/") or path.endswith("/"):
        raise ValueError("GRAFITE_RUNTIME_DIR must be an absolute directory path")
    return path


def instances(service):
    # Manual token mode does not need POSIX discovery or fcntl.
    if os.name != "posix":
        raise RuntimeError("Automatic local discovery requires POSIX")
    import fcntl

    pattern = re.compile(re.escape(service) + r"-([0-9a-f]{32})\.json")
    try:
        root = os.open(directory(), os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    except FileNotFoundError:
        return []
    found = []
    try:
        info = os.fstat(root)
        if (not stat.S_ISDIR(info.st_mode) or info.st_uid != os.geteuid()
                or stat.S_IMODE(info.st_mode) != 0o700):
            raise RuntimeError("Runtime directory must be owned by this user with mode 0700")
        # No pathname reopening after validating the directory.
        for name in sorted(os.listdir(root)):
            match = pattern.fullmatch(name)
            if not match:
                continue
            try:
                fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK,
                             dir_fd=root)
            except FileNotFoundError:
                continue  # service closed while enumerating
            except OSError as exc:
                if exc.errno == errno.ELOOP:
                    raise RuntimeError("Symlink runtime descriptor rejected") from exc
                raise
            try:
                info = os.fstat(fd)
                if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid()
                        or stat.S_IMODE(info.st_mode) != 0o600):
                    raise RuntimeError("Unsafe runtime descriptor")
                try:
                    fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
                except OSError as exc:
                    if exc.errno not in (errno.EAGAIN, errno.EACCES):
                        raise
                else:
                    continue  # no exclusive listener lock: stale, including PID reuse
                # Read a bounded complete record even if read() returns
                # a short result. The inode is immutable after publication.
                data = bytearray()
                while len(data) <= 4096:
                    chunk = os.read(fd, 4097 - len(data))
                    if not chunk:
                        break
                    data.extend(chunk)
                if len(data) > 4096:
                    raise RuntimeError("Oversized runtime descriptor")
                try:
                    item = json.loads(data)
                except (ValueError, UnicodeError):
                    # Do not expose malformed file contents in diagnostics.
                    raise RuntimeError("Malformed runtime descriptor") from None
                if (not isinstance(item, dict) or type(item.get("version")) is not int
                        or item["version"] != 1 or item.get("service") != service
                        or item.get("instance") != match.group(1)
                        or type(item.get("pid")) is not int or item["pid"] <= 0
                        or type(item.get("port")) is not int
                        or not 1 <= item["port"] <= 65535
                        or not isinstance(item.get("token"), str)
                        or not re.fullmatch(r"[0-9a-f]{64}", item["token"])):
                    raise RuntimeError("Invalid runtime descriptor")
                found.append(item)
            finally:
                os.close(fd)
    finally:
        os.close(root)
    return found


def select(service, port=None, instance=None):
    candidates = [item for item in instances(service)
                  if (port is None or item["port"] == port)
                  and (instance is None or item["instance"] == instance)]
    if not candidates:
        raise RuntimeError("No matching local service; start it with --listen=PORT")
    if len(candidates) != 1:
        raise RuntimeError("Multiple local instances; use instances, --port or --instance")
    return candidates[0]


def public_info(item):
    return {key: item[key] for key in ("service", "instance", "pid", "port")}
