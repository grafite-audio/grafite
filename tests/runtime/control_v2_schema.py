"""Conformance checks for the JSON Schema subset used by control-v2.json.

Not a general JSON Schema or OpenAPI validator. Unknown schema keywords
fail rather than silently accepting a new unsupported constraint.
"""
import json
import math
from pathlib import Path
import re


SPEC = json.loads((Path(__file__).resolve().parents[2] /
                   "docs/openapi/control-v2.json").read_text(encoding="utf-8"))
SCHEMAS = SPEC["components"]["schemas"]


def check(value, schema):
    unknown = set(schema) - {
        "$ref", "type", "properties", "required", "additionalProperties",
        "const", "enum", "pattern", "maxLength", "minimum", "maximum",
        "items", "minItems", "maxItems", "oneOf", "anyOf", "description", "default"}
    if unknown:
        raise AssertionError("Unsupported schema keywords: " + repr(unknown))
    if "$ref" in schema:
        name = schema["$ref"][len("#/components/schemas/"):]
        check(value, SCHEMAS[name])
        if name == "U64" and int(value) > 2**64 - 1:
            raise ValueError("uint64 overflow")
        return
    if "const" in schema and (type(value) is not type(schema["const"]) or
                              value != schema["const"]):
        raise ValueError("const")
    if "enum" in schema and value not in schema["enum"]:
        raise ValueError("enum")
    for union in ("oneOf", "anyOf"):
        if union in schema:
            matches = 0
            for branch in schema[union]:
                try:
                    check(value, branch)
                except ValueError:
                    continue
                matches += 1
            if matches == 0 or (union == "oneOf" and matches != 1):
                raise ValueError(union)
    types = {
        "object": lambda v: isinstance(v, dict),
        "array": lambda v: isinstance(v, list),
        "string": lambda v: isinstance(v, str),
        "boolean": lambda v: type(v) is bool,
        "integer": lambda v: type(v) is int,
        "number": lambda v: type(v) in (int, float) and math.isfinite(v),
        "null": lambda v: v is None,
    }
    if "type" in schema and not types[schema["type"]](value):
        raise ValueError("type")
    if "properties" in schema:
        if set(schema["required"]) - set(value):
            raise ValueError("required")
        if schema.get("additionalProperties") is False and set(value) - set(schema["properties"]):
            raise ValueError("additionalProperties")
        for key, child in schema["properties"].items():
            if key in value:
                check(value[key], child)
    if "pattern" in schema and re.fullmatch(schema["pattern"], value) is None:
        raise ValueError("pattern")
    if "maxLength" in schema and len(value) > schema["maxLength"]:
        raise ValueError("string length")
    # GRAFITE metadata has an additional UTF-8 byte limit, not a
    # JSON Schema maxLength interpretation.
    if schema.get("maxLength") == 1024 and len(value.encode("utf-8")) > 1024:
        raise ValueError("wire metadata byte limit")
    for key, compare in (("minimum", lambda a, b: a >= b),
                         ("maximum", lambda a, b: a <= b),
                         ("minItems", lambda a, b: len(a) >= b),
                         ("maxItems", lambda a, b: len(a) <= b)):
        if key in schema and not compare(value, schema[key]):
            raise ValueError(key)
    if "items" in schema:
        for v in value:
            check(v, schema["items"])


def request(path, value):
    schema = SPEC["paths"][path]["post"]["requestBody"]["content"][
        "application/json"]["schema"]
    check(value, schema)


def response(path, method, status, value):
    path = path.split("?", 1)[0]
    for template, operations in SPEC["paths"].items():
        pattern = re.sub(r"\\\{[^}]+\\\}", r"[^/]+", re.escape(template))
        if re.fullmatch(pattern, path) and method.lower() in operations:
            schema = operations[method.lower()]["responses"][str(status)][
                "content"]["application/json"]["schema"]
            check(value, schema)
            return
    # Tests of intentionally unknown routes do not have a path schema.
    if status >= 400:
        check(value, SCHEMAS["Error"])
        return
    raise AssertionError("Undocumented v2 response: " + path)
