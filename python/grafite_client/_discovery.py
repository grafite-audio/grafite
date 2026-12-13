"""POSIX local service discovery; never print or persist bearer credentials."""

import errno
import os
import re
import stat
from dataclasses import dataclass

from ._transport import decode


def directory():
    path = os.environ.get("GRAFITE_RUNTIME_DIR")
    if path is None:
        return "/tmp/grafite-{}".format(os.geteuid())
    if len(path) < 2 or not path.startswith("/") or path.endswith("/"):
        raise ValueError("GRAFITE_RUNTIME_DIR must be an absolute directory path")
    return path


def records(service):
    # Manual token mode does not need POSIX discovery or fcntl.
    if os.name != "posix":
        raise RuntimeError("Automatic local discovery requires POSIX")
    import fcntl
    if service not in ("grafited", "grafite_synth"):
        raise ValueError("unknown local service")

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
                    item = decode(data)
                except RuntimeError:
                    # Do not expose malformed file contents in diagnostics.
                    raise RuntimeError("Malformed runtime descriptor") from None
                if (not isinstance(item, dict) or type(item.get("version")) is not int
                        or item["version"] != 1 or item.get("service") != service
                        or item.get("instance") != match.group(1)
                        or type(item.get("pid")) is not int or not 1 <= item["pid"] <= 2**64-1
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


def select_record(service, port=None, instance=None):
    if port is not None and (type(port) is not int or not 1 <= port <= 65535):
        raise ValueError("invalid port")
    if instance is not None and (not isinstance(instance, str) or
                                 not re.fullmatch(r"[0-9a-f]{32}", instance)):
        raise ValueError("invalid instance ID")
    candidates = [item for item in records(service)
                  if (port is None or item["port"] == port)
                  and (instance is None or item["instance"] == instance)]
    if not candidates:
        raise RuntimeError("No matching local service; start it with --listen=PORT")
    if len(candidates) != 1:
        raise RuntimeError("Multiple local instances; use instances, --port or --instance")
    return candidates[0]


def public_info(item):
    return {key: item[key] for key in ("service", "instance", "pid", "port")}


@dataclass(frozen=True)
class LocalInstance:
    instance: str
    pid: int
    port: int


def discover():
    """List live generic services without returning bearer credentials."""
    return tuple(LocalInstance(r["instance"], r["pid"], r["port"])
                 for r in records("grafited"))
