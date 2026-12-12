"""候选目录和安装包共用的 gold 文件选择规则。"""

import os
from pathlib import Path


HELP_LANGUAGES = {"de", "es", "fr", "it", "pt", "ru", "sr-latn", "tr"}
STAGE_MANIFEST = "openoffice-full-source-stage.json"


def gold_files(source, stats=None):
    """只排除根目录用户资料、构建清单、指定帮助语言。统计不含个人资料。"""
    if stats is None:
        stats = {}
    stats.update(excluded_foreign_help_files=0, excluded_foreign_help_bytes=0,
                 excluded_stage_manifest_bytes=0)

    def fail(error):
        raise error

    for directory, folders, names in os.walk(source, onerror=fail):
        current = Path(directory)
        rel = current.relative_to(source)
        parts = tuple(part.casefold() for part in rel.parts)
        if not parts:
            folders[:] = [d for d in folders if d.casefold() != "openoffice-profile"]
        folders.sort()
        foreign = (parts[:3] == ("editors", "web-apps", "apps") and (
            (parts[4:5] == ("help",) and len(parts) >= 6 and parts[5] in HELP_LANGUAGES) or
            (parts[4:7] == ("main", "resources", "help") and len(parts) >= 8 and parts[7] in HELP_LANGUAGES)))
        for name in sorted(names):
            path = current / name
            if foreign:
                stats["excluded_foreign_help_files"] += 1
                stats["excluded_foreign_help_bytes"] += path.stat().st_size
            elif not parts and name.casefold() == STAGE_MANIFEST:
                stats["excluded_stage_manifest_bytes"] = path.stat().st_size
            else:
                yield (rel / name).as_posix(), path
