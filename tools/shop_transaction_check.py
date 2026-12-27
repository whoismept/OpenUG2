#!/usr/bin/env python3
"""Extract the production shop boundary for the GL-free transaction test."""
import pathlib
import re
import sys

source = pathlib.Path(sys.argv[1]).read_text()
out = pathlib.Path(sys.argv[2])


def function(name):
    start = re.search(r"static (?:void|int) " + name + r"\([^\n]*\) \{", source)
    if not start:
        return ""
    end = start.end()
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start.start():end] + "\n"


state = "\n".join(line for line in source.splitlines()
                  if line.startswith("static ") and "g_shop_txn" in line and "(" not in line)
functions = "".join(function(name) for name in (
    "shop_remember_car", "shop_remember", "shop_choose", "shop_cancel", "shop_settle"))
reset = re.search(r"else if \(act == MM_NEW_CAREER\) \{(.*?)career_new\(&career\);", source, re.S).group(1)
swap_start = source.index("carname = next_car;")
swap = source[source.rindex("n2_mod_catalog(", 0, swap_start):source.index("if(g_stage1_requested)", swap_start)]
fit_reset = "\n".join(line for line in swap.splitlines() if "g_fit_pending" in line)
car_gate = re.search(r"if \((pending_car >= 0[^\n]*?)\) \{", source).group(1)
track_gate = re.search(r"if \((pending_track >= 0(?! && pending_track == airport)[^\n]*?)\) \{", source).group(1)
delete_cancel = next(line.strip() for line in source.splitlines() if "if (g_shop_txn && g_shop_txn_custom" in line)
settle = source.index("shop_settle(&shop_menu")
menu = source.index("else if (act == MM_NEW_CAREER)")
shutdown = source[source.rindex("    race_log_stop(&race_log)"):]
out.write_text(state + "\n" + functions + "\n" + f'''
static void test_car_loaded(void) {{ {fit_reset} }}
static void test_delete(const char *name) {{ {delete_cancel} garage_remove(&g_custom, name); }}
static int test_car_can_change(int pending_car) {{ return {car_gate}; }}
static int test_track_can_change(int pending_track) {{ return {track_gate}; }}
static void test_new_career(Career *career) {{
    {reset}
    career_new(career);
    garage_new(&g_garage);
}}
static void test_shutdown(ShopMenu *m, ShopUi *ui, Career *career, const char *file) {{
    {"shop_settle(m, ui, career, 1, file);" if 'shop_settle(' in shutdown else '(void)m; (void)ui; (void)career; (void)file;'}
    {"shop_cancel();" if 'shop_cancel();' in shutdown else ''}
}}
static const int test_settles_before_menu = {int(settle < menu)};
static const int test_settles_at_shutdown = {int('shop_settle(' in shutdown)};
static const int test_cancels_at_shutdown = {int('shop_cancel();' in shutdown)};
''')
