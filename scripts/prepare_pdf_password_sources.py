"""为本地 PDF 构建生成两个修正后的翻译单元，保持原始源目录只读。"""

from pathlib import Path
import sys


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("PDF 源码或构建规则已变化，请复核密码往返修正")
    return text.replace(old, new)


def prepare(build):
    pdf = build.parents[1] / "DesktopEditors/core/PdfFile"
    rules = (build / "Makefile").read_text(encoding="utf-8")
    # 加密流的 Length 包含加密开销，解密后实际可读字节更少。
    # 不能把 EOF 当作数据写入图案流、元数据或其他二进制流。
    fixes = {
        "PdfEditor.cpp": (
            "pStream->WriteChar(pImage->getChar());",
            "{\n\t\t\t\tconst int ch = pImage->getChar();\n"
            "\t\t\t\tif (ch == EOF) break;\n"
            "\t\t\t\tpStream->WriteChar(static_cast<unsigned char>(ch));\n\t\t\t}",
        ),
        # 密码写出分支必须在首个对象前结束 PDF 文件头注释。
        "SrcWriter/Document.cpp": (
            "pStream->WriteStr(c_sPdfHeader);\n\n\t\tpXref->WriteToStream",
            'pStream->WriteStr(c_sPdfHeader);\n\t\tpStream->WriteStr("\\n");\n\n\t\tpXref->WriteToStream',
        ),
    }
    for name, fix in fixes.items():
        source = pdf / name
        copy = build / ("password_" + source.name)
        patched = replace_once(source.read_text(encoding="utf-8"), *fix)
        copy.write_text(patched, encoding="utf-8")
        # 保留 qmake 生成的对象名、头文件依赖和其余模块的编译参数。
        relative = Path("../../DesktopEditors/core/PdfFile") / name
        rules = replace_once(rules, " " + str(relative) + "\n",
                             f' -I"{relative.parent}" {copy.name}\n')
        rules = replace_once(rules, ": " + str(relative) + " ", f": {copy.name} {relative} ")
    (build / "Makefile.password").write_text(rules, encoding="utf-8")


if __name__ == "__main__":
    prepare(Path(sys.argv[1]).resolve())
