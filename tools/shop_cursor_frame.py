"""Extract the host's cursor updates so the test runs their real frame order."""
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text()
start = source.index("            int want_cursor =")
end = source.index("\n", source.index("            shop_cursor_update(", start)) + 1
blocks = [(start, source[start:end])]
# Include the separate shop owner while testing the old host as well.
marker = "            static int cursor_shown, cursor_before;"
if marker in source:
    start = source.rindex("        {", 0, source.index(marker))
    end = source.index("\n        }", source.index(marker)) + len("\n        }")
    blocks.append((start, source[start:end]))
Path(sys.argv[2]).write_text("\n".join(block for _, block in sorted(blocks)) + "\n")
