#!/usr/bin/env python3
"""Export PRINTER_CONFIG from epson_print_conf.py to JSON (no runtime deps)."""

import ast
import json
from pathlib import Path


def eval_node(node):
    if isinstance(node, ast.Constant):
        v = node.value
        if isinstance(v, bytes):
            return v.decode("latin-1")
        return v
    if isinstance(node, ast.Str):  # py<3.8
        return node.s
    if isinstance(node, ast.Bytes):
        return node.s.decode("latin-1")
    if isinstance(node, ast.Num):
        return node.n
    if isinstance(node, ast.Name):
        if node.id == "range":
            return "range"
        raise ValueError(f"unsupported name: {node.id}")
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
        return -eval_node(node.operand)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.BitXor):
        return eval_node(node.left) ^ eval_node(node.right)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.BitAnd):
        return eval_node(node.left) & eval_node(node.right)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.BitOr):
        return eval_node(node.left) | eval_node(node.right)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.LShift):
        return eval_node(node.left) << eval_node(node.right)
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.RShift):
        return eval_node(node.left) >> eval_node(node.right)
    if isinstance(node, ast.Call):
        if isinstance(node.func, ast.Name) and node.func.id == "range":
            args = [eval_node(a) for a in node.args]
            return list(range(*args))
        if isinstance(node.func, ast.Name) and node.func.id == "chain":
            out = []
            for arg in node.args:
                out.extend(eval_node(arg))
            return out
        if isinstance(node.func, ast.Attribute) and node.func.attr == "encode":
            return eval_node(node.func.value).encode("latin-1").decode("latin-1")
    if isinstance(node, ast.Dict):
        return {
            eval_node(k): eval_node(v)
            for k, v in zip(node.keys, node.values)
            if k is not None
        }
    if isinstance(node, ast.List):
        return [eval_node(e) for e in node.elts]
    if isinstance(node, ast.Tuple):
        return [eval_node(e) for e in node.elts]
    raise ValueError(f"unsupported node: {ast.dump(node)}")


def expand_aliases(config):
    for name, data in list(config.items()):
        if "alias" in data:
            aliases = data.pop("alias")
            for alias in aliases:
                if alias not in config:
                    config[alias] = dict(data)
    for name, data in list(config.items()):
        if "same-as" in data:
            same = data["same-as"]
            if same in config:
                merged = dict(config[same])
                merged.update({k: v for k, v in data.items() if k != "same-as"})
                config[name] = merged
    return config


def main():
    src = Path(__file__).resolve().parents[1] / "epson_print_conf.py"
    tree = ast.parse(src.read_text(encoding="utf-8"))
    config = None
    for node in tree.body:
        if isinstance(node, ast.ClassDef) and node.name == "EpsonPrinter":
            for item in node.body:
                if isinstance(item, ast.Assign):
                    for target in item.targets:
                        if isinstance(target, ast.Name) and target.id == "PRINTER_CONFIG":
                            config = eval_node(item.value)
    if config is None:
        raise SystemExit("PRINTER_CONFIG not found")
    config = expand_aliases(config)
    out = Path(__file__).resolve().parents[1] / "cpp" / "data" / "printer_config.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        json.dump(config, f, indent=2, ensure_ascii=False)
    print(f"Wrote {len(config)} printer entries to {out}")


if __name__ == "__main__":
    main()
