"""为已暂存的中文演示编辑器补齐视图按钮提示，避免加载时因空提示进入只读模式。"""
import argparse
import json
from pathlib import Path


def stage_hints(runtime: Path) -> None:
    target = runtime / "editors/web-apps/apps/presentationeditor/main/locale/zh.json"
    target = target.resolve(strict=True)
    if not target.is_relative_to((Path(__file__).resolve().parents[1] / "build").resolve()):
        raise ValueError("仅允许更新 build 下的候选运行目录")
    hints = {
        "OutlineView": "大纲视图",
        "NotesPage": "备注页",
        "HandoutMaster": "讲义母版",
        "NotesMaster": "备注母版",
        "ReadingView": "阅读视图",
    }
    strings = json.loads(target.read_text(encoding="utf-8-sig"))
    missing = {"PE.Views.ViewTab.tip" + key: value for key, value in hints.items()
               if not strings.get("PE.Views.ViewTab.tip" + key)}
    if missing:
        strings.update(missing)
        temp = target.with_suffix(".json.tmp")
        with temp.open("x", encoding="utf-8") as stream:
            json.dump(strings, stream, ensure_ascii=False, separators=(",", ":"))
        temp.replace(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    stage_hints(parser.parse_args().runtime)
