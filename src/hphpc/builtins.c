/* builtins.c — PHP-compatible standard library function table. */
#include "builtins.h"

Type *ty_int, *ty_i8, *ty_i16, *ty_i32, *ty_i64, *ty_i128,
    *ty_u8, *ty_u16, *ty_u32, *ty_u64, *ty_usize, *ty_isize,
    *ty_float, *ty_f32, *ty_f64, *ty_bool, *ty_string, *ty_void, *ty_mixed,
    *ty_null;

static Builtin *tbl = NULL;
static size_t tbl_len = 0, tbl_cap = 0;

Type *type_array_of(const Type *elem) {
    Type *t = type_new(TY_ARRAY);
    t->elem = elem;
    return t;
}

static void add(const char *name, BuiltinShape shape, const Type *ret,
                bool unsafe, bool variadic) {
    if (tbl_len == tbl_cap) {
        tbl_cap = tbl_cap ? tbl_cap * 2 : 64;
        tbl = xrealloc(tbl, tbl_cap * sizeof(Builtin));
    }
    tbl[tbl_len++] = (Builtin){ intern(name), shape, ret, unsafe, variadic };
}

void builtins_init(void) {
    if (ty_int) return;
    ty_int = type_new(TY_INT);
    ty_i8 = type_new(TY_I8); ty_i16 = type_new(TY_I16);
    ty_i32 = type_new(TY_I32); ty_i64 = type_new(TY_I64);
    ty_i128 = type_new(TY_I128);
    ty_u8 = type_new(TY_U8); ty_u16 = type_new(TY_U16);
    ty_u32 = type_new(TY_U32); ty_u64 = type_new(TY_U64);
    ty_usize = type_new(TY_USIZE); ty_isize = type_new(TY_ISIZE);
    ty_float = type_new(TY_FLOAT); ty_f32 = type_new(TY_F32); ty_f64 = type_new(TY_F64);
    ty_bool = type_new(TY_BOOL);
    ty_string = type_new(TY_STRING);
    ty_void = type_new(TY_VOID);
    ty_mixed = type_new(TY_MIXED);
    ty_null = type_new(TY_NULL);

    /* PHP string functions */
    add("strlen",        B_LEN,     ty_int,    false, false);
    add("count",         B_LEN,     ty_int,    false, false);
    add("sizeof",        B_LEN,     ty_int,    false, false);
    add("strtoupper",    B_STR1,    ty_string, false, false);
    add("strtolower",    B_STR1,    ty_string, false, false);
    add("ucfirst",       B_STR1,    ty_string, false, false);
    add("lcfirst",       B_STR1,    ty_string, false, false);
    add("trim",          B_STR1,    ty_string, false, false);
    add("ltrim",         B_MISC,    ty_string, false, false);
    add("rtrim",         B_MISC,    ty_string, false, false);
    add("chop",          B_STR1,    ty_string, false, false);
    add("strrev",        B_STR1,    ty_string, false, false);
    add("str_repeat",    B_INT_STR, ty_string, false, false);
    add("str_pad",       B_MISC,    ty_string, false, false);
    add("str_replace",   B_MISC,    ty_string, false, false);
    add("substr",        B_MISC,    ty_string, false, false);
    add("strstr",        B_STR2,    ty_mixed,  false, false);   /* string|false, PHP-style */
    add("strchr",        B_STR2,    ty_mixed,  false, false);   /* alias, string|false */
    add("strpos",        B_MISC,    ty_mixed,  false, false);   /* (hay, needle[, offset]) -> int|false, PHP-style */
    add("str_contains",  B_STR2,    ty_bool,   false, false);
    add("str_starts_with", B_STR2,  ty_bool,   false, false);
    add("str_ends_with", B_STR2,    ty_bool,   false, false);
    add("strcmp",        B_CMP,     ty_int,    false, false);
    add("strncmp",       B_MISC,    ty_int,    false, false);
    add("strncasecmp",   B_MISC,    ty_int,    false, false);
    add("strcasecmp",    B_CMP,     ty_int,    false, false);
    add("explode",       B_STR2,    type_array_of(ty_string), false, false);
    add("split",         B_STR2,    type_array_of(ty_string), false, false);
    add("implode",       B_MISC,    ty_string, false, false);
    add("join",          B_MISC,    ty_string, false, false);
    add("nl2br",         B_STR1,    ty_string, false, false);
    add("number_format", B_MISC,    ty_string, false, false);   /* (n[, dec[, dsep[, tsep]]]) */
    add("unset",         B_MISC,    ty_void,   false, false);
    add("json_encode",   B_MISC,    ty_string, false, false);
    add("json_encode_pretty", B_STR1, ty_string, false, false);   /* 2nd impl: flags & 1 = pretty */
    add("json_decode",   B_STR_INT, ty_mixed,  false, false);

    /* regex (PCRE-style, /pattern/flags with i s m) */
    add("preg_match",      B_MISC, ty_mixed,  false, false);  /* (pat, subj) -> matches|false */
    add("preg_match_all",  B_MISC, ty_mixed,  false, false);  /* (pat, subj) -> array of matches|false */
    add("preg_replace",    B_MISC, ty_mixed,  false, false);  /* (pat, rep, subj) -> string|false */
    add("preg_split",      B_MISC, ty_mixed,  false, false);  /* (pat, subj) -> array */
    add("preg_grep",       B_MISC, ty_mixed,  false, false);  /* (pat, array) -> filtered */

    /* crypto */
    add("sha256",           B_STR1, ty_string, false, false);
    add("hash_hmac",        B_MISC, ty_mixed,  false, false);  /* (algo, data, key[, raw]) */
    add("password_hash",    B_STR1, ty_string, false, false);
    add("password_verify",  B_STR2, ty_bool,   false, false);
    add("random_bytes",     B_INT_INT, ty_string, false, false);
    add("hash_equals",      B_STR2, ty_bool,   false, false);

    /* time */
    add("mktime",           B_MISC, ty_int,    false, false);  /* (h, i, s, m, d, y) */
    add("strtotime",        B_STR1, ty_int,    false, false);

    /* http extras */
    add("http_post",        B_MISC, ty_mixed,  false, false);  /* (url, body[, headers]) */
    add("parse_url",        B_STR1, ty_mixed,  false, false);
    add("http_build_query", B_STR1, ty_string, false, false);

    /* mysql client */
    add("mysql_connect",   B_MISC, ty_mixed,  false, false);  /* (host[, port[, user[, pass[, db]]]]) */
    add("mysql_query",     B_MISC, ty_mixed,  false, false);  /* (conn, sql) -> rows|affected|false */
    add("mysql_exec",      B_MISC, ty_mixed,  false, false);  /* (conn, sql) -> affected|false */
    add("mysql_insert_id", B_MISC, ty_int,    false, false);
    add("mysql_close",     B_MISC, ty_bool,   false, false);
    add("mysql_escape",    B_STR1, ty_string, false, false);
    /* 1 arg, or 2 with PHP's $raw_output flag (real SHA-1/MD5 digests) */
    add("md5",           B_MISC,    ty_string, false, false);
    add("sha1",          B_MISC,    ty_string, false, false);
    add("crc32",         B_STR1,    ty_int,    false, false);
    add("base64_encode", B_STR1,    ty_string, false, false);
    add("base64_decode", B_STR1,    ty_string, false, false);
    add("urlencode",     B_STR1,    ty_string, false, false);
    add("urldecode",     B_STR1,    ty_string, false, false);
    add("htmlentities",  B_STR1,    ty_string, false, false);
    add("htmlspecialchars", B_STR1,  ty_string, false, false);
    add("sprintf",       B_MISC,    ty_string, false, false);
    add("printf",        B_MISC,    ty_int,    false, false);
    add("vsprintf",      B_MISC,    ty_string, false, false);
    add("ord",           B_STR1,    ty_int,    false, false);
    add("chr",           B_INT_INT, ty_string, false, false);
    add("bin2hex",       B_STR1,    ty_string, false, false);
    add("hex2bin",       B_STR1,    ty_string, false, false);
    add("str_split",     B_MISC,    type_array_of(ty_string), false, false);
    add("ucwords",       B_STR1,    ty_string, false, false);
    add("wordwrap",      B_MISC,    ty_string, false, false);
    add("similar_text",  B_STR2,    ty_int,    false, false);
    add("levenshtein",   B_STR2,    ty_int,    false, false);

    /* array functions */
    add("array",         B_ARRAY,   ty_mixed,  false, true);
    add("array_keys",    B_KEYS,    ty_mixed,  false, false);
    add("array_values",  B_VALUES,  ty_mixed,  false, false);
    add("array_merge",   B_MISC,    ty_mixed,  false, true);
    add("array_slice",   B_MISC,    ty_mixed,  false, false);
    add("array_reverse", B_SORTISH, ty_mixed,  false, false);
    add("array_sum",     B_MISC,    ty_mixed,  false, false);
    add("array_product", B_MISC,    ty_mixed,  false, false);
    add("array_unique",  B_SORTISH, ty_mixed,  false, false);
    add("in_array",      B_MISC,    ty_bool,   false, false);
    add("array_key_exists", B_MISC, ty_bool,   false, false);
    add("isset",         B_MISC,    ty_bool,   false, true);
    add("range",         B_RANGE,   ty_mixed,  false, false);
    add("compact",       B_MISC,    ty_mixed,  false, false);
    add("array_column",  B_MISC,    ty_mixed,  false, false);
    add("array_chunk",   B_MISC,    ty_mixed,  false, false);
    add("array_pad",     B_MISC,    ty_mixed,  false, false);
    add("array_replace", B_MISC,    ty_mixed,  false, false);
    add("array_fill_keys", B_MISC,  ty_mixed,  false, false);
    add("array_key_first", B_MISC,  ty_mixed,  false, false);
    add("array_key_last",  B_MISC,  ty_mixed,  false, false);
    add("usort",         B_MISC,    ty_bool,   false, false);
    add("uasort",        B_MISC,    ty_bool,   false, false);
    add("uksort",        B_MISC,    ty_bool,   false, false);
    add("array_walk",    B_MISC,    ty_bool,   false, false);
    add("array_walk_recursive", B_MISC, ty_bool, false, false);
    add("substr_count",  B_STR2,    ty_int,    false, false);
    add("str_shuffle",   B_STR1,    ty_string, false, false);
    add("strip_tags",    B_MISC,    ty_string, false, false);
    add("html_entity_decode", B_STR1, ty_string, false, false);
    add("array_map",     B_MISC,    ty_mixed,  false, true);
    add("array_filter",  B_MISC,    ty_mixed,  false, true);
    add("array_reduce",  B_MISC,    ty_mixed,  false, false);
    add("array_flip",    B_SORTISH, ty_mixed,  false, false);
    add("array_fill",    B_MISC,    ty_mixed,  false, false);
    add("array_combine", B_MISC,    ty_mixed,  false, false);
    add("array_diff",    B_MISC,    ty_mixed,  false, true);
    add("array_intersect", B_MISC,  ty_mixed,  false, true);
    add("array_push",    B_MISC,    ty_int,    false, true);
    add("array_pop",     B_MISC,    ty_mixed,  false, false);
    add("array_shift",   B_MISC,    ty_mixed,  false, false);
    add("array_unshift", B_MISC,    ty_int,    false, true);
    add("array_splice",  B_MISC,    ty_mixed,  false, false);
    add("shuffle",       B_MISC,    ty_bool,   false, false);
    add("sort",          B_SORT,    ty_bool,   false, false);
    add("rsort",         B_SORT,    ty_bool,   false, false);
    add("ksort",         B_SORT,    ty_bool,   false, false);
    add("krsort",        B_SORT,    ty_bool,   false, false);
    add("asort",         B_SORT,    ty_bool,   false, false);
    add("array_search",   B_MISC,    ty_mixed,  false, false);
    add("end",           B_MISC,    ty_mixed,  false, false);
    add("reset",         B_MISC,    ty_mixed,  false, false);

    /* math */
    add("max",           B_MAXMIN,  ty_mixed,  false, true);
    add("min",           B_MAXMIN,  ty_mixed,  false, true);
    add("rand",          B_MISC,    ty_int,    false, false);
    add("mt_rand",       B_MISC,    ty_float,  false, false);
    add("srand",         B_MISC,    ty_void,   false, false);
    add("mt_srand",      B_MISC,    ty_void,   false, false);
    add("random_int",    B_MISC,    ty_int,    false, false);
    add("fgetc",         B_MISC,    ty_mixed,  false, false);   /* string|false at EOF, PHP-style */
    add("abs",           B_ABS,     ty_mixed,  false, false);
    add("round",         B_MISC,    ty_mixed,  false, false);
    add("floor",         B_ABS,     ty_float,  false, false);
    add("ceil",          B_ABS,     ty_float,  false, false);
    add("sqrt",          B_ABS,     ty_float,  false, false);
    add("pow",           B_MISC,    ty_mixed,  false, false);
    add("intdiv",        B_MISC,    ty_int,    false, false);
    add("fmod",          B_MISC,    ty_float,  false, false);
    add("sin",           B_ABS,     ty_float,  false, false);
    add("cos",           B_ABS,     ty_float,  false, false);
    add("tan",           B_ABS,     ty_float,  false, false);
    add("atan",          B_ABS,     ty_float,  false, false);
    add("atan2",         B_MISC,    ty_float,  false, false);
    add("asin",          B_ABS,     ty_float,  false, false);
    add("acos",          B_ABS,     ty_float,  false, false);
    add("log",           B_MISC,    ty_float,  false, false);   /* log($x[, $base]) */
    add("log2",          B_ABS,     ty_float,  false, false);
    add("log10",         B_ABS,     ty_float,  false, false);
    add("exp",           B_ABS,     ty_float,  false, false);
    add("is_nan",        B_ABS,     ty_bool,   false, false);
    add("is_finite",     B_ABS,     ty_bool,   false, false);
    add("is_infinite",   B_ABS,     ty_bool,   false, false);
    add("pi",            B_MISC,    ty_float,  false, false);
    add("M_PI",          B_MISC,    ty_float,  false, false);
    add("deg2rad",       B_ABS,     ty_float,  false, false);
    add("rad2deg",       B_ABS,     ty_float,  false, false);
    add("hypot",         B_MISC,    ty_float,  false, false);
    add("lcg_value",     B_MISC,    ty_float,  false, false);

    /* type juggling helpers */
    add("is_int",        B_ABS,     ty_bool,   false, false);
    add("is_integer",    B_ABS,     ty_bool,   false, false);
    add("is_float",      B_ABS,     ty_bool,   false, false);
    add("is_string",     B_ABS,     ty_bool,   false, false);
    add("is_bool",       B_ABS,     ty_bool,   false, false);
    add("is_array",      B_ABS,     ty_bool,   false, false);
    add("is_null",       B_ABS,     ty_bool,   false, false);
    add("is_numeric",    B_ABS,     ty_bool,   false, false);
    add("intval",        B_ABS,     ty_int,    false, false);
    add("floatval",      B_ABS,     ty_float,  false, false);
    add("doubleval",     B_ABS,     ty_float,  false, false);
    add("strval",        B_ABS,     ty_string, false, false);
    add("boolval",       B_ABS,     ty_bool,   false, false);
    add("gettype",       B_ABS,     ty_string, false, false);
    add("var_dump",      B_MISC,    ty_void,   false, true);
    add("print_r",       B_MISC,    ty_string, false, true);
    add("var_export",    B_MISC,    ty_string, false, true);
    add("serialize",     B_ABS,     ty_string, false, false);
    add("unserialize",   B_ABS,     ty_mixed,  false, false);

    /* io / process */
    add("readline",      B_STR1,    ty_string, false, false);
    add("file_get_contents", B_STR1, ty_mixed, false, false);   /* string|false, PHP-style */
    add("file_put_contents", B_MISC, ty_mixed, false, false);   /* int bytes|false, PHP-style */
/* filesystem helpers */
    add("file_exists",   B_STR1,    ty_bool,   false, false);
    add("is_dir",        B_STR1,    ty_bool,   false, false);
    add("filesize",      B_STR1,    ty_int,    false, false);
    add("mkdir",         B_MISC,    ty_bool,   false, false);   /* (path[, recursive[, mode]]) */
    add("rmdir",         B_STR1,    ty_bool,   false, false);
    add("unlink",        B_STR1,    ty_bool,   false, false);
    add("rename",        B_STR2,    ty_bool,   false, false);
    add("copy",          B_STR2,    ty_mixed,  false, false);   /* bool|false */
    add("fgets",         B_STR1,    ty_mixed,  false, false);   /* string|false at EOF, PHP-style */
    add("fwrite",        B_STR2,    ty_int,    false, false);
    add("fopen",         B_STR2,    ty_mixed,  false, false);
    add("fclose",        B_STR1,    ty_bool,   false, false);
    add("scandir",       B_STR1,    type_array_of(ty_string), false, false);
    add("dirname",       B_STR1,    ty_string, false, false);
    add("basename",      B_MISC,    ty_string, false, false);
    add("pathinfo",      B_MISC,    ty_mixed,  false, false);
    add("realpath",      B_STR1,    ty_mixed,  false, false);
    add("is_file",       B_STR1,    ty_bool,   false, false);
    add("is_readable",   B_STR1,    ty_bool,   false, false);
    add("is_writable",   B_STR1,    ty_bool,   false, false);
    add("touch",         B_STR1,    ty_bool,   false, false);
    add("glob",          B_STR1,    type_array_of(ty_string), false, false);
    add("sys_get_temp_dir", B_ZERO, ty_string, false, false);
    add("checkdate",     B_MISC,    ty_bool,   false, false);
    add("fread",         B_MISC,    ty_string, false, false);
    add("feof",          B_MISC,    ty_bool,   false, false);
    add("http_get",      B_STR1,    ty_mixed,  false, false);
    add("https_get",     B_STR1,    ty_mixed,  false, false);
    add("http_request",  B_MISC,    ty_mixed,  false, false);
    /* sockets — the transport layer for library code (lib/websocket.hphp) */
    add("stream_socket_server", B_MISC, ty_mixed,  false, false);
    add("stream_socket_client", B_MISC, ty_mixed,  false, false);
    add("stream_socket_accept", B_MISC, ty_mixed,  false, false);
    add("stream_socket_accept2", B_MISC, ty_mixed, false, false);   /* (srv, timeoutMs): false on timeout */
    add("stream_set_blocking",  B_MISC, ty_bool,   false, false);
    add("stream_ready",         B_MISC, type_array_of(ty_mixed), false, false);
    add("stream_recv",          B_MISC, ty_string, false, false);
    add("stream_send",          B_MISC, ty_int,    false, false);
    add("stream_eof",           B_MISC, ty_bool,   false, false);
    add("stream_peer",          B_MISC, ty_string, false, false);
    add("stream_close",         B_MISC, ty_bool,   false, false);
    add("getcwd",       B_ZERO,    ty_string, false, false);
    /* number base conversion */
    add("decbin",        B_INT_INT, ty_string, false, false);
    add("decoct",        B_INT_INT, ty_string, false, false);
    add("dechex",        B_INT_INT, ty_string, false, false);
    add("bindec",        B_STR1,    ty_int,    false, false);
    add("octdec",        B_STR1,    ty_int,    false, false);
    add("hexdec",        B_STR1,    ty_int,    false, false);
    add("getenv",        B_STR1,    ty_string, false, false);
    add("putenv",        B_STR1,    ty_bool,   false, false);
    add("php_uname",     B_MISC,    ty_string, false, false);
    add("phpversion",    B_MISC,    ty_string, false, false);
    add("php_sapi_name", B_MISC,    ty_string, false, false);
    add("microtime",     B_MISC,    ty_float,  false, false);
    add("hrtime",        B_MISC,    ty_int,    false, false);
    add("memory_get_usage", B_MISC, ty_int,    false, false);
    add("memory_get_peak_usage", B_MISC, ty_int, false, false);
    add("gc_collect_cycles", B_MISC, ty_int,   false, false);
    add("sys_getloadavg", B_MISC,   ty_mixed,  false, false);
    add("php_logo_guid", B_MISC,    ty_string, false, false);
    add("date",          B_MISC,    ty_string, false, false);   /* (fmt[, ts]) */
    add("time",          B_MISC,    ty_int,    false, false);
    add("usleep",        B_INT_INT, ty_void,   false, false);
    add("sleep",         B_INT_INT, ty_int,    false, false);
    add("exit",          B_MISC,    ty_void,   false, false);
    add("die",           B_MISC,    ty_void,   false, false);
    add("php_sapi",      B_MISC,    ty_string, false, false);

    /* UI layer (hphp_ui.c): windows, controls, menus, dialogs, timers */
    add("ui_dispatch",    B_INT_INT, ty_int,     false, false);
    add("ui_run_main",    B_ZERO,    ty_void,    false, false);
    add("ui_quit",        B_ZERO,    ty_void,    false, false);
    add("ui_window",      B_MISC,    ty_int,     false, false);
    add("ui_show",        B_MISC,    ty_int,     false, false);
    add("ui_title",       B_MISC,    ty_int,     false, false);
    add("ui_size",        B_MISC,    ty_int,     false, false);
    add("ui_pos",         B_MISC,    ty_int,     false, false);
    add("ui_close",       B_MISC,    ty_int,     false, false);
    add("ui_alive",       B_MISC,    ty_bool,    false, false);
    add("ui_add",         B_MISC,    ty_int,     false, false);
    add("ui_set",         B_MISC,    ty_int,     false, false);
    add("ui_get",         B_MISC,    ty_string,  false, false);
    add("ui_enable",      B_MISC,    ty_int,     false, false);
    add("ui_move",        B_MISC,    ty_int,     false, false);
    add("ui_focus",       B_MISC,    ty_int,     false, false);
    add("ui_select_all",  B_MISC,    ty_int,     false, false);
    add("ui_items",       B_MISC,    ty_int,     false, false);
    add("ui_remove",      B_MISC,    ty_int,     false, false);
    add("ui_clear",       B_MISC,    ty_int,     false, false);
    add("ui_ctrl_show",   B_MISC,    ty_int,     false, false);
    add("ui_selected",    B_MISC,    ty_int,     false, false);
    add("ui_select",      B_MISC,    ty_int,     false, false);
    add("ui_item_text",   B_MISC,    ty_string,  false, false);
    add("ui_check_get",   B_MISC,    ty_int,     false, false);
    add("ui_check_set",   B_MISC,    ty_int,     false, false);
    add("ui_progress",    B_MISC,    ty_int,     false, false);
    add("ui_slider_get",  B_MISC,    ty_int,     false, false);
    add("ui_slider_set",  B_MISC,    ty_int,     false, false);
    add("ui_bg",          B_MISC,    ty_int,     false, false);
    add("ui_fg",          B_MISC,    ty_int,     false, false);
    add("ui_font",        B_MISC,    ty_int,     false, false);
    add("ui_menu",        B_MISC,    ty_int,     false, false);
    add("ui_menu_item",   B_MISC,    ty_int,     false, false);
    add("ui_menu_sep",    B_MISC,    ty_int,     false, false);
    add("ui_menu_check",  B_MISC,    ty_int,     false, false);
    add("ui_on",          B_MISC,    ty_int,     false, false);
    add("ui_timer",       B_MISC,    ty_int,     false, false);
    add("ui_msg",         B_MISC,    ty_int,     false, false);
    add("ui_open_file",   B_MISC,    ty_mixed,   false, false);
    add("ui_save_file",   B_MISC,    ty_mixed,   false, false);
    add("ui_pick_folder", B_MISC,    ty_mixed,   false, false);
    add("ui_pick_color",  B_MISC,    ty_mixed,   false, false);
    add("ui_clip_set",    B_STR1,    ty_int,     false, false);
    add("ui_clip_get",    B_ZERO,    ty_string,  false, false);
    add("ui_theme",       B_MISC,    ty_int,     false, false);
    add("ui_style",       B_MISC,    ty_int,     false, false);
    add("ui_accent",      B_MISC,    ty_int,     false, false);
    add("ui_radius",      B_MISC,    ty_int,     false, false);
    add("ui_range",       B_MISC,    ty_int,     false, false);
    add("ui_repaint",     B_MISC,    ty_int,     false, false);
    add("ui_input_margin", B_MISC,   ty_int,     false, false);
    add("ui_raise",       B_MISC,    ty_int,     false, false);
    add("ui_svg",         B_MISC,    ty_int,     false, false);
    add("ui_picture",     B_MISC,    ty_int,     false, false);
    add("ui_text_px",      B_MISC,    ty_int,     false, false);
    add("ui_text_lines",   B_MISC,    ty_int,     false, false);
    add("ui_enabled",     B_MISC,    ty_bool,    false, false);
    add("ui_rect",        B_MISC,    type_array_of(ty_int), false, false);
    add("ui_client_size", B_MISC,    type_array_of(ty_int), false, false);
    add("ui_scroll",      B_MISC,    type_array_of(ty_int), false, false);
    add("ui_count",        B_MISC,    ty_int,     false, false);
    add("ui_progress_get", B_MISC,    ty_int,     false, false);

    /* embedded Chromium (WebView2): HolyBrowser's engine */
    add("ui_hwnd",          B_MISC,    ty_int,     false, false);
    /* canvas: a surface a script paints itself (drawing, fonts, input).
     * Every coordinate is a logical 96-dpi pixel, so an HTML/CSS engine can
     * lay out in one coordinate space and look the same at any display scale. */
    add("ui_font_new",     B_MISC,    ty_int,     false, false);
    add("ui_font_family_exists", B_MISC, ty_bool, false, false);
    add("ui_font_width",   B_MISC,    ty_int,     false, false);
    add("ui_font_height",  B_MISC,    ty_int,     false, false);
    add("ui_draw_clear",   B_MISC,    ty_int,     false, false);
    add("ui_draw_rect",    B_MISC,    ty_int,     false, false);
    add("ui_draw_round",   B_MISC,    ty_int,     false, false);
    add("ui_draw_line",    B_MISC,    ty_int,     false, false);
    add("ui_draw_text",    B_MISC,    ty_int,     false, false);
    add("ui_draw_image",   B_MISC,    ty_int,     false, false);
    add("ui_image_size",   B_STR1,    type_array_of(ty_int), false, false);
    add("ui_draw_clip",    B_MISC,    ty_int,     false, false);
    add("ui_draw_unclip",  B_MISC,    ty_int,     false, false);
    add("ui_canvas_size",  B_MISC,    type_array_of(ty_int), false, false);
    add("ui_canvas_pixel", B_MISC,    ty_int,     false, false);
    add("ui_canvas_invalidate", B_MISC, ty_int,    false, false);
    add("ui_canvas_flush", B_MISC,    ty_int,     false, false);
    add("ui_cursor",       B_MISC,    ty_int,     false, false);
    add("ui_css",          B_MISC,    ty_int,     false, false);
    add("ui_class",        B_MISC,    ty_int,     false, false);

    /* child processes (hphp_std.c): the integrated terminal and the IDE's
     * runner. Start a command in a directory, poll its two output pipes
     * without blocking, write to its stdin, ask whether it is still alive,
     * read the exit code, and close or kill it. `proc_*` and not `ui_*`:
     * nothing here touches a window, which is what makes a runner testable
     * from a script that has no UI at all. */
    add("shell_exec",    B_STR1,    ty_mixed,  false, false);   /* (cmd) -> stdout|string|false, PHP-style */
    add("exec",          B_STR1,    ty_mixed,  false, false);   /* (cmd) -> last-line|string|false, PHP-style */
    add("passthru",      B_STR1,    ty_void,   false, false);   /* (cmd) -> prints to stdout, returns void */

    /* ANSI color constants for print / println / input */
    add("RESET",         B_MISC,    ty_int,    false, false);
    add("BLACK",         B_MISC,    ty_int,    false, false);
    add("RED",           B_MISC,    ty_int,    false, false);
    add("GREEN",         B_MISC,    ty_int,    false, false);
    add("YELLOW",        B_MISC,    ty_int,    false, false);
    add("BLUE",          B_MISC,    ty_int,    false, false);
    add("MAGENTA",       B_MISC,    ty_int,    false, false);
    add("CYAN",          B_MISC,    ty_int,    false, false);
    add("WHITE",         B_MISC,    ty_int,    false, false);
    add("BRIGHT_BLACK", B_MISC,    ty_int,    false, false);
    add("BRIGHT_RED",   B_MISC,    ty_int,    false, false);
    add("BRIGHT_GREEN", B_MISC,    ty_int,    false, false);
    add("BRIGHT_YELLOW",B_MISC,    ty_int,    false, false);
    add("BRIGHT_BLUE",  B_MISC,    ty_int,    false, false);
    add("BRIGHT_MAGENTA",B_MISC,   ty_int,    false, false);
    add("BRIGHT_CYAN",  B_MISC,    ty_int,    false, false);
    add("BRIGHT_WHITE", B_MISC,    ty_int,    false, false);

    add("print",         B_PRINTF_COLOR, ty_void, false, true);   /* (string, int color?) -> void */
    add("println",       B_PRINTLN_COLOR, ty_void, false, true);  /* (string, int color?) -> void */
    add("input",         B_READLINE_COLOR, ty_string, false, true); /* (string prompt, int color?) -> string */

    add("proc_open",     B_MISC,    ty_mixed,  false, false);   /* CWD-aware equivalent of proc_* start */
    add("proc_get_status", B_MISC,  ty_mixed,  false, false);   /* (h) -> array */

    add("proc_start",     B_MISC,    ty_int,     false, false);   /* (cmd, cwd) -> handle|0 */
    add("proc_read",      B_MISC,    ty_string,  false, false);   /* (h[, max]) -> stdout so far */
    add("proc_read_err",  B_MISC,    ty_string,  false, false);   /* (h[, max]) -> stderr so far */
    add("proc_write",     B_MISC,    ty_int,     false, false);   /* (h, data) -> bytes written */
    add("proc_alive",     B_MISC,    ty_bool,    false, false);   /* (h) -> 1 while running */
    add("proc_exit",      B_MISC,    ty_int,     false, false);   /* (h) -> code, -1 while running */
    add("proc_close",     B_MISC,    ty_int,     false, false);   /* (h) -> release the slot */
    add("proc_kill",      B_MISC,    ty_int,     false, false);   /* (h) -> terminate the tree */

    add("ui_browser_ready", B_ZERO,    ty_bool,    false, false);
    add("ui_browser_loader",B_ZERO,    ty_string,  false, false);
    add("ui_browser_new",   B_MISC,    ty_int,     false, false);
    add("ui_browser_free",  B_MISC,    ty_int,     false, false);
    add("ui_browser_fit",   B_MISC,    ty_int,     false, false);
    add("ui_browser_go",    B_MISC,    ty_int,     false, false);
    add("ui_browser_html",  B_MISC,    ty_int,     false, false);
    add("ui_browser_back",  B_MISC,    ty_int,     false, false);
    add("ui_browser_forward",B_MISC,   ty_int,     false, false);
    add("ui_browser_reload",B_MISC,    ty_int,     false, false);
    add("ui_browser_stop",  B_MISC,    ty_int,     false, false);
    add("ui_browser_can_back",   B_MISC, ty_bool,  false, false);
    add("ui_browser_can_forward",B_MISC, ty_bool,  false, false);
    add("ui_browser_url",   B_MISC,    ty_string,  false, false);
    add("ui_browser_favicon", B_MISC,   ty_string, false, false);
    add("ui_browser_title", B_MISC,    ty_string,  false, false);
    add("ui_browser_zoom",  B_MISC,    ty_int,     false, false);
    add("ui_browser_zoom_get", B_MISC, ty_float,  false, false);
    add("ui_browser_devtools",  B_MISC, ty_int,    false, false);
    add("ui_browser_devtools_fit", B_MISC, ty_int,   false, false);
    add("ui_browser_devtools_ready", B_MISC, ty_int, false, false);
    add("ui_browser_print",   B_MISC,    ty_int,    false, false);
    add("ui_browser_post",  B_MISC, ty_int,    false, false);
    add("ui_browser_on",    B_MISC,    ty_int,     false, false);
    add("ui_browser_key",   B_MISC,    ty_int,     false, false);
    add("ui_browser_visible",B_MISC,    ty_int,     false, false);

    /* threading: workers, channels, mutexes, barriers, atomics */
    add("thr_spawn",       B_MISC,  ty_mixed,  false, false);  /* (closure[, args]) -> tid|false */
    add("thr_join",        B_MISC,  ty_mixed,  false, false);  /* (tid) -> bool */
    add("thr_current",     B_ZERO,  ty_int,    false, false);
    add("thr_id",          B_ZERO,  ty_int,    false, false);  /* OS-level id */
    add("thr_sleep_ms",    B_INT_INT, ty_void, false, false);
    add("thr_cpu_count",   B_ZERO,  ty_int,    false, false);
    add("thr_parallel_map", B_MISC, ty_mixed,  false, false); /* (closure, items[, workers]) -> array */
    add("chan_new",        B_INT_INT, ty_int,  false, false);  /* (capacity) -> id */
    add("chan_send",       B_MISC,  ty_bool,   false, false);  /* (ch, value), throws when closed */
    add("chan_recv",       B_MISC,  ty_mixed,  false, false);  /* (ch) -> value|false (closed+drained) */
    add("chan_try_send",   B_MISC,  ty_bool,   false, false);
    add("chan_try_recv",   B_MISC,  ty_mixed,  false, false);  /* value|false */
    add("chan_close",      B_MISC,  ty_bool,   false, false);
    add("mutex_new",       B_ZERO,  ty_int,    false, false);
    add("mutex_lock",      B_MISC,  ty_bool,   false, false);
    add("mutex_trylock",   B_MISC,  ty_bool,   false, false);
    add("mutex_unlock",    B_MISC,  ty_bool,   false, false);
    add("mutex_free",      B_MISC,  ty_bool,   false, false);
    add("barrier_new",     B_INT_INT, ty_int,  false, false);
    add("barrier_wait",    B_MISC,  ty_int,    false, false);  /* -> arrival index */
    add("atomic_new",      B_MISC,  ty_int,    false, false);  /* ([init]) -> id */
    add("atomic_get",      B_MISC,  ty_int,    false, false);
    add("atomic_set",      B_MISC,  ty_bool,   false, false);
    add("atomic_add",      B_MISC,  ty_int,    false, false);  /* -> previous value */
    add("atomic_cas",      B_MISC,  ty_bool,   false, false);

    /* unsafe: raw memory & ffi */
    add("malloc",        B_INT_INT, ty_mixed,  true,  false);
    add("free",          B_MISC,    ty_void,   true,  false);
    add("memcpy",        B_MISC,    ty_mixed,  true,  false);
    add("memset",        B_MISC,    ty_mixed,  true,  false);
    add("ffi_load",      B_STR1,    ty_mixed,  true,  false);
    add("ffi_call",      B_MISC,    ty_mixed,  true,  true);
    add("heap_dump",     B_MISC,    ty_string, true,  false);

    /* ported with the challenge runtime: generic transport, SQLite,
     * string builders and typed int arrays (hphp_uring.c,
     * hphp_sqlite.c, hphp_std.c). Bounds-skipping and raw-pointer
     * builtins carry the unsafe flag; enforcement comes later. */
    add("accept_emfile",              B_MISC,  ty_bool, false, false);
    add("arr_clear",                  B_MISC,  ty_bool, false, false);
    add("arr_free",                   B_MISC,  ty_bool, true, false);
    add("bt_close",                   B_MISC,  ty_bool, false, false);
    add("bt_col_int",                 B_MISC,  ty_int, false, false);
    add("bt_col_int_at",              B_MISC,  ty_int, false, false);
    add("bt_col_len",                 B_MISC,  ty_int, true, false);
    add("bt_col_off",                 B_MISC,  ty_int, true, false);
    add("bt_cols",                    B_MISC,  ty_int, false, false);
    add("bt_count_key",               B_MISC,  ty_int, false, false);
    add("bt_count_range",             B_MISC,  ty_int, false, false);
    add("bt_first",                   B_MISC,  ty_int, false, false);
    add("bt_last",                    B_MISC,  ty_int, false, false);
    add("bt_multi_keys",              B_MISC,  ty_int, false, false);
    add("bt_multi_payloads",          B_MISC,  ty_bool, true, false);
    add("bt_multi_release",           B_MISC,  ty_bool, true, false);
    add("bt_multi_seek",              B_MISC,  ty_int, true, false);
    add("bt_next",                    B_MISC,  ty_int, false, false);
    add("bt_open",                    B_MISC,  ty_int, true, false);
    add("bt_open_safe",               B_MISC,  ty_int, false, false);
    add("bt_page_release",            B_MISC,  ty_bool, true, false);
    add("bt_payload_pin",             B_MISC,  ty_int, true, false);
    add("bt_payload_ptr",             B_MISC,  ty_int, true, false);
    add("bt_payload_size",            B_MISC,  ty_int, false, false);
    add("bt_prev",                    B_MISC,  ty_int, false, false);
    add("bt_read",                    B_MISC,  ty_int, true, false);
    add("bt_root",                    B_MISC,  ty_int, true, false);
    add("bt_rowid",                   B_MISC,  ty_int, false, false);
    add("bt_seek",                    B_MISC,  ty_int, false, false);
    add("bt_tail",                    B_MISC,  ty_int, true, false);
    add("epoll_add",                  B_MISC,  ty_int, false, false);
    add("epoll_del",                  B_MISC,  ty_int, false, false);
    add("epoll_mod",                  B_MISC,  ty_int, false, false);
    add("epoll_wait2",                B_MISC,  ty_int, false, false);
    add("epoll_wait_iarr2",           B_MISC,  ty_bool, true, false);
    add("epoll_wait_iarr2_safe",      B_MISC,  ty_bool, false, false);
    add("epoll_wait_into",            B_MISC,  ty_int, false, false);
    add("http_request_bounds",        B_MISC,  ty_int, false, false);
    add("iarr_data_ptr",              B_MISC,  ty_int, true, false);
    add("iarr_get",                   B_MISC,  ty_int, false, false);
    add("iarr_get_fast",              B_MISC,  ty_int, true, false);
    add("iarr_len",                   B_MISC,  ty_int, false, false);
    add("iarr_new",                   B_MISC,  ty_int, false, false);
    add("iarr_new_uninit",            B_MISC,  ty_int, true, false);
    add("iarr_release",               B_MISC,  ty_bool, true, false);
    add("iarr_set",                   B_MISC,  ty_bool, false, false);
    add("iarr_set_fast",              B_MISC,  ty_bool, true, false);
    add("int_digits",                 B_MISC,  ty_int, false, false);
    add("json_num_field",             B_MISC,  ty_int, false, false);
    add("json_str_field",             B_MISC,  ty_string, false, false);
    add("jwt_verifier_new",           B_MISC,  ty_string, false, false);
    add("jwt_verify",                 B_MISC,  ty_string, false, false);
    add("jwt_verify_prepared",        B_MISC,  ty_string, false, false);
    add("live_allocs",                B_MISC,  ty_mixed, false, false);
    add("live_bytes",                 B_MISC,  ty_mixed, false, false);
    add("nofile_limit",               B_MISC,  ty_int, false, false);
    add("object_free",                B_MISC,  ty_bool, true, false);
    add("runtime_diag_write",         B_MISC,  ty_bool, false, false);
    add("runtime_stats",              B_MISC,  ty_string, false, false);
    add("sb_bytes",                   B_MISC,  ty_bool, true, false);
    add("sb_data_ptr",                B_MISC,  ty_int, true, false);
    add("sb_discard",                 B_MISC,  ty_bool, true, false);
    add("sb_int",                     B_MISC,  ty_bool, false, false);
    add("sb_json",                    B_MISC,  ty_int, false, false);
    add("sb_json_str",                B_MISC,  ty_int, false, false);
    add("sb_len",                     B_MISC,  ty_int, false, false);
    add("sb_new",                     B_MISC,  ty_int, false, false);
    add("sb_prepend",                 B_MISC,  ty_bool, false, false);
    add("sb_put",                     B_MISC,  ty_bool, false, false);
    add("sb_reserve",                 B_MISC,  ty_bool, false, false);
    add("scalar_binop",               B_MISC,  ty_mixed, false, false);
    add("scope_begin",                B_MISC,  ty_bool, false, false);
    add("scope_end",                  B_MISC,  ty_bool, true, false);
    add("sqlite_bg_checkpoint_active", B_MISC,  ty_mixed, false, false);
    add("sqlite_bg_checkpoint_hold",  B_MISC,  ty_mixed, false, false);
    add("sqlite_bg_checkpoint_start", B_MISC,  ty_mixed, false, false);
    add("sqlite_bg_checkpoint_tick",  B_MISC,  ty_mixed, false, false);
    add("sqlite_bind_int",            B_MISC,  ty_bool, false, false);
    add("sqlite_bind_text",           B_MISC,  ty_bool, false, false);
    add("sqlite_busy_timeout",        B_MISC,  ty_bool, false, false);
    add("sqlite_changes",             B_MISC,  ty_int, false, false);
    add("sqlite_clear_bindings",      B_MISC,  ty_bool, false, false);
    add("sqlite_close",               B_MISC,  ty_mixed, false, false);
    add("sqlite_column_int",          B_MISC,  ty_int, false, false);
    add("sqlite_column_text",         B_MISC,  ty_string, false, false);
    add("sqlite_errmsg",              B_MISC,  ty_mixed, false, false);
    add("sqlite_exec",                B_MISC,  ty_bool, false, false);
    add("sqlite_extended_errcode",    B_MISC,  ty_int, false, false);
    add("sqlite_finalize",            B_MISC,  ty_bool, false, false);
    add("sqlite_is_lock_error",       B_MISC,  ty_bool, false, false);
    add("sqlite_last_insert_rowid",   B_MISC,  ty_int, false, false);
    add("sqlite_open",                B_MISC,  ty_int, true, false);
    add("sqlite_open_safe",           B_MISC,  ty_int, false, false);
    add("sqlite_open_vfs",            B_MISC,  ty_int, true, false);
    add("sqlite_prepare",             B_MISC,  ty_int, true, false);
    add("sqlite_prepare_safe",        B_MISC,  ty_int, false, false);
    add("sqlite_reset",               B_MISC,  ty_int, false, false);
    add("sqlite_status",              B_MISC,  ty_string, false, false);
    add("sqlite_step",                B_MISC,  ty_int, false, false);
    add("str_at_eq",                  B_MISC,  ty_bool, false, false);
    add("str_find_range",             B_MISC,  ty_int, false, false);
    add("str_free",                   B_MISC,  ty_bool, true, false);
    add("str_from_bytes",             B_MISC,  ty_string, true, false);
    add("str_int_range",              B_MISC,  ty_int, false, false);
    add("str_persist",                B_MISC,  ty_string, false, false);
    add("str_pos_ci",                 B_MISC,  ty_mixed, false, false);
    add("str_prefix_ci",              B_MISC,  ty_mixed, false, false);
    add("str_to_int",                 B_MISC,  ty_int, false, false);
    add("str_to_int_range",           B_MISC,  ty_int, false, false);
    add("str_trim_range",             B_MISC,  ty_mixed, false, false);
    add("stream_ready_into",          B_MISC,  ty_bool, true, false);
    add("stream_recv_release",        B_MISC,  ty_int, false, false);
    add("stream_send2",               B_MISC,  ty_int, false, false);
    add("stream_send2_nb",            B_MISC,  ty_int, false, false);
    add("stream_send_nb",             B_MISC,  ty_int, false, false);
    add("stream_send_sb",             B_MISC,  ty_int, false, false);
    add("stream_set_nodelay",         B_MISC,  ty_bool, false, false);
    add("stream_set_socket_buffers",  B_MISC,  ty_bool, false, false);
    add("stream_socket_server_reuseport", B_MISC,  ty_int, false, false);
    add("uring_active",               B_MISC,  ty_bool, false, false);
    add("uring_direct",               B_MISC,  ty_bool, false, false);
    add("uring_direct_slots",         B_MISC,  ty_int, false, false);

    /* raw-memory accessors for programs that used *($p + n) */
    add("sb_take",                    B_MISC,  ty_string, true, false);
    add("sb_take_safe",               B_MISC,  ty_string, false, false);
    add("u8_at",                      B_MISC,  ty_int, true, false);
    add("str_u8_at",                  B_MISC,  ty_int, false, false);
    add("u8_set",                     B_MISC,  ty_int, true, false);
    add("i64_at",                     B_MISC,  ty_int, true, false);
    add("str_i64_at",                 B_MISC,  ty_int, false, false);
    add("i64_set",                    B_MISC,  ty_int, true, false);

    /* bare-metal / freestanding intrinsics (BuffyOS) */
    add("u16_at",                     B_MISC,  ty_u16, true, false);
    add("u16_set",                    B_MISC,  ty_u16, true, false);
    add("u32_at",                     B_MISC,  ty_u32, true, false);
    add("u32_set",                    B_MISC,  ty_u32, true, false);
    add("u64_at",                     B_MISC,  ty_u64, true, false);
    add("u64_set",                    B_MISC,  ty_u64, true, false);
    add("volatile_read_u8",           B_MISC,  ty_u8,  true, false);
    add("volatile_read_u16",          B_MISC,  ty_u16, true, false);
    add("volatile_read_u32",          B_MISC,  ty_u32, true, false);
    add("volatile_read_u64",          B_MISC,  ty_u64, true, false);
    add("volatile_write_u8",          B_MISC,  ty_void, true, false);
    add("volatile_write_u16",         B_MISC,  ty_void, true, false);
    add("volatile_write_u32",         B_MISC,  ty_void, true, false);
    add("volatile_write_u64",         B_MISC,  ty_void, true, false);
    add("mmio_read8",                 B_MISC,  ty_u8,  true, false);
    add("mmio_read16",                B_MISC,  ty_u16, true, false);
    add("mmio_read32",                B_MISC,  ty_u32, true, false);
    add("mmio_read64",                B_MISC,  ty_u64, true, false);
    add("mmio_write8",                B_MISC,  ty_void, true, false);
    add("mmio_write16",               B_MISC,  ty_void, true, false);
    add("mmio_write32",               B_MISC,  ty_void, true, false);
    add("mmio_write64",               B_MISC,  ty_void, true, false);
    add("inb",                        B_MISC,  ty_u8,  true, false);
    add("inw",                        B_MISC,  ty_u16, true, false);
    add("inl",                        B_MISC,  ty_u32, true, false);
    add("outb",                       B_MISC,  ty_void, true, false);
    add("outw",                       B_MISC,  ty_void, true, false);
    add("outl",                       B_MISC,  ty_void, true, false);
    add("io_wait",                    B_MISC,  ty_void, true, false);
    add("cli",                        B_MISC,  ty_void, true, false);
    add("sti",                        B_MISC,  ty_void, true, false);
    add("hlt",                        B_MISC,  ty_void, true, false);
    add("rdtsc",                      B_MISC,  ty_u64, true, false);
    add("read_cr0",                   B_MISC,  ty_u64, true, false);
    add("read_cr2",                   B_MISC,  ty_u64, true, false);
    add("read_cr3",                   B_MISC,  ty_u64, true, false);
    add("write_cr3",                  B_MISC,  ty_void, true, false);
    add("invlpg",                     B_MISC,  ty_void, true, false);
    add("rdmsr",                      B_MISC,  ty_u64, true, false);
    add("wrmsr",                      B_MISC,  ty_void, true, false);
    add("Ok",                         B_MISC,  ty_mixed, false, false);
    add("Err",                        B_MISC,  ty_mixed, false, false);

    /* PHP 8 standard library compatibility builtins */
    add("array_diff_key",             B_MISC,  ty_mixed,  false, true);
    add("array_intersect_key",        B_MISC,  ty_mixed,  false, true);
    add("array_diff_assoc",           B_MISC,  ty_mixed,  false, true);
    add("array_intersect_assoc",      B_MISC,  ty_mixed,  false, true);
    add("array_count_values",         B_MISC,  ty_mixed,  false, false);
    add("array_is_list",              B_MISC,  ty_bool,   false, false);
    add("array_find",                 B_MISC,  ty_mixed,  false, false);
    add("array_find_key",             B_MISC,  ty_mixed,  false, false);
    add("array_any",                  B_MISC,  ty_bool,   false, false);
    add("array_all",                  B_MISC,  ty_bool,   false, false);
    add("array_change_key_case",      B_MISC,  ty_mixed,  false, false);
    add("array_rand",                 B_MISC,  ty_mixed,  false, false);
    add("stripos",                    B_MISC,  ty_mixed,  false, false);
    add("strrpos",                    B_MISC,  ty_mixed,  false, false);
    add("strripos",                   B_MISC,  ty_mixed,  false, false);
    add("str_ireplace",               B_MISC,  ty_string, false, false);
    add("substr_replace",             B_MISC,  ty_string, false, false);
    add("chunk_split",                B_MISC,  ty_string, false, false);
    add("str_word_count",             B_MISC,  ty_mixed,  false, false);
    add("str_increment",              B_STR1,  ty_string, false, false);
    add("str_decrement",              B_STR1,  ty_string, false, false);
    add("stristr",                    B_MISC,  ty_mixed,  false, false);
    add("strtr",                      B_MISC,  ty_string, false, false);
    add("preg_quote",                 B_MISC,  ty_string, false, false);
    add("str_getcsv",                 B_MISC,  ty_mixed,  false, false);
    add("parse_str",                  B_MISC,  ty_mixed,  false, false);
    add("rawurlencode",               B_STR1,  ty_string, false, false);
    add("rawurldecode",               B_STR1,  ty_string, false, false);
    add("filemtime",                  B_STR1,  ty_mixed,  false, false);
    add("tempnam",                    B_STR2,  ty_mixed,  false, false);
    add("file",                       B_MISC,  ty_mixed,  false, false);
    add("hash",                       B_MISC,  ty_mixed,  false, false);
    add("clamp",                      B_MISC,  ty_mixed,  false, false);
    add("fdiv",                       B_MISC,  ty_float,  false, false);
    add("base_convert",               B_MISC,  ty_string, false, false);
    add("get_debug_type",             B_ABS,   ty_string, false, false);
    add("is_scalar",                  B_ABS,   ty_bool,   false, false);

    /* Stock PHP stdlib Milestone 1 + package config + mail() */
    add("acosh", B_MISC, ty_mixed, false, false);
    add("addcslashes", B_MISC, ty_mixed, false, false);
    add("addslashes", B_MISC, ty_mixed, false, false);
    add("array_first", B_MISC, ty_mixed, false, false);
    add("array_last", B_MISC, ty_mixed, false, false);
    add("array_merge_recursive", B_MISC, ty_mixed, false, false);
    add("array_replace_recursive", B_MISC, ty_mixed, false, false);
    add("arsort", B_MISC, ty_mixed, false, false);
    add("asinh", B_MISC, ty_mixed, false, false);
    add("atanh", B_MISC, ty_mixed, false, false);
    add("chdir", B_MISC, ty_mixed, false, false);
    add("chmod", B_MISC, ty_mixed, false, false);
    add("clearstatcache", B_MISC, ty_mixed, false, false);
    add("closedir", B_MISC, ty_mixed, false, false);
    add("convert_uudecode", B_MISC, ty_mixed, false, false);
    add("convert_uuencode", B_MISC, ty_mixed, false, false);
    add("cosh", B_MISC, ty_mixed, false, false);
    add("count_chars", B_MISC, ty_mixed, false, false);
    add("ctype_alnum", B_MISC, ty_mixed, false, false);
    add("ctype_alpha", B_MISC, ty_mixed, false, false);
    add("ctype_cntrl", B_MISC, ty_mixed, false, false);
    add("ctype_digit", B_MISC, ty_mixed, false, false);
    add("ctype_graph", B_MISC, ty_mixed, false, false);
    add("ctype_lower", B_MISC, ty_mixed, false, false);
    add("ctype_print", B_MISC, ty_mixed, false, false);
    add("ctype_punct", B_MISC, ty_mixed, false, false);
    add("ctype_space", B_MISC, ty_mixed, false, false);
    add("ctype_upper", B_MISC, ty_mixed, false, false);
    add("ctype_xdigit", B_MISC, ty_mixed, false, false);
    add("date_default_timezone_get", B_MISC, ty_mixed, false, false);
    add("date_default_timezone_set", B_MISC, ty_mixed, false, false);
    add("date_parse", B_MISC, ty_mixed, false, false);
    add("disk_free_space", B_MISC, ty_mixed, false, false);
    add("disk_total_space", B_MISC, ty_mixed, false, false);
    add("diskfreespace", B_MISC, ty_mixed, false, false);
    add("error_clear_last", B_MISC, ty_mixed, false, false);
    add("error_get_last", B_MISC, ty_mixed, false, false);
    add("error_log", B_MISC, ty_mixed, false, false);
    add("escapeshellarg", B_MISC, ty_mixed, false, false);
    add("escapeshellcmd", B_MISC, ty_mixed, false, false);
    add("expm1", B_MISC, ty_mixed, false, false);
    add("extension_loaded", B_MISC, ty_mixed, false, false);
    add("fflush", B_MISC, ty_mixed, false, false);
    add("fgetcsv", B_MISC, ty_mixed, false, false);
    add("fileatime", B_MISC, ty_mixed, false, false);
    add("filectime", B_MISC, ty_mixed, false, false);
    add("filegroup", B_MISC, ty_mixed, false, false);
    add("fileinode", B_MISC, ty_mixed, false, false);
    add("fileowner", B_MISC, ty_mixed, false, false);
    add("fileperms", B_MISC, ty_mixed, false, false);
    add("filetype", B_MISC, ty_mixed, false, false);
    add("filter_has_var", B_MISC, ty_mixed, false, false);
    add("filter_id", B_MISC, ty_mixed, false, false);
    add("filter_input", B_MISC, ty_mixed, false, false);
    add("filter_input_array", B_MISC, ty_mixed, false, false);
    add("filter_list", B_MISC, ty_mixed, false, false);
    add("filter_var", B_MISC, ty_mixed, false, false);
    add("filter_var_array", B_MISC, ty_mixed, false, false);
    add("flock", B_MISC, ty_mixed, false, false);
    add("fnmatch", B_MISC, ty_mixed, false, false);
    add("fpassthru", B_MISC, ty_mixed, false, false);
    add("fpow", B_MISC, ty_mixed, false, false);
    add("fputcsv", B_MISC, ty_mixed, false, false);
    add("fputs", B_MISC, ty_mixed, false, false);
    add("fseek", B_MISC, ty_mixed, false, false);
    add("fstat", B_MISC, ty_mixed, false, false);
    add("ftell", B_MISC, ty_mixed, false, false);
    add("ftruncate", B_MISC, ty_mixed, false, false);
    add("function_exists", B_MISC, ty_mixed, false, false);
    add("gc_disable", B_MISC, ty_mixed, false, false);
    add("gc_enable", B_MISC, ty_mixed, false, false);
    add("gc_enabled", B_MISC, ty_mixed, false, false);
    add("gc_status", B_MISC, ty_mixed, false, false);
    add("get_loaded_extensions", B_MISC, ty_mixed, false, false);
    add("getdate", B_MISC, ty_mixed, false, false);
    add("gethostname", B_MISC, ty_mixed, false, false);
    add("getmygid", B_MISC, ty_mixed, false, false);
    add("getmypid", B_MISC, ty_mixed, false, false);
    add("getmyuid", B_MISC, ty_mixed, false, false);
    add("getrandmax", B_MISC, ty_mixed, false, false);
    add("gettimeofday", B_MISC, ty_mixed, false, false);
    add("gmdate", B_MISC, ty_mixed, false, false);
    add("gmmktime", B_MISC, ty_mixed, false, false);
    add("gmstrftime", B_MISC, ty_mixed, false, false);
    add("hash_algos", B_MISC, ty_mixed, false, false);
    add("hash_copy", B_MISC, ty_mixed, false, false);
    add("hash_file", B_MISC, ty_mixed, false, false);
    add("hash_final", B_MISC, ty_mixed, false, false);
    add("hash_hkdf", B_MISC, ty_mixed, false, false);
    add("hash_hmac_algos", B_MISC, ty_mixed, false, false);
    add("hash_hmac_file", B_MISC, ty_mixed, false, false);
    add("hash_init", B_MISC, ty_mixed, false, false);
    add("hash_pbkdf2", B_MISC, ty_mixed, false, false);
    add("hash_update", B_MISC, ty_mixed, false, false);
    add("hash_update_file", B_MISC, ty_mixed, false, false);
    add("hash_update_stream", B_MISC, ty_mixed, false, false);
    add("htmlspecialchars_decode", B_MISC, ty_mixed, false, false);
    add("idate", B_MISC, ty_mixed, false, false);
    add("inet_ntop", B_MISC, ty_mixed, false, false);
    add("inet_pton", B_MISC, ty_mixed, false, false);
    add("ini_get", B_MISC, ty_mixed, false, false);
    add("ini_parse_quantity", B_MISC, ty_mixed, false, false);
    add("ini_restore", B_MISC, ty_mixed, false, false);
    add("ini_set", B_MISC, ty_mixed, false, false);
    add("ip2long", B_MISC, ty_mixed, false, false);
    add("is_callable", B_MISC, ty_mixed, false, false);
    add("is_countable", B_MISC, ty_mixed, false, false);
    add("is_double", B_MISC, ty_mixed, false, false);
    add("is_executable", B_MISC, ty_mixed, false, false);
    add("is_iterable", B_MISC, ty_mixed, false, false);
    add("is_link", B_MISC, ty_mixed, false, false);
    add("is_long", B_MISC, ty_mixed, false, false);
    add("is_object", B_MISC, ty_mixed, false, false);
    add("is_resource", B_MISC, ty_mixed, false, false);
    add("is_writeable", B_MISC, ty_mixed, false, false);
    add("iterator_count", B_MISC, ty_mixed, false, false);
    add("iterator_to_array", B_MISC, ty_mixed, false, false);
    add("json_last_error", B_MISC, ty_mixed, false, false);
    add("json_last_error_msg", B_MISC, ty_mixed, false, false);
    add("json_validate", B_MISC, ty_mixed, false, false);
    add("key_exists", B_MISC, ty_mixed, false, false);
    add("link", B_MISC, ty_mixed, false, false);
    add("localtime", B_MISC, ty_mixed, false, false);
    add("log1p", B_MISC, ty_mixed, false, false);
    add("long2ip", B_MISC, ty_mixed, false, false);
    add("lstat", B_MISC, ty_mixed, false, false);
    add("mail", B_MISC, ty_mixed, false, false);
    add("mb_check_encoding", B_MISC, ty_mixed, false, false);
    add("mb_chr", B_MISC, ty_mixed, false, false);
    add("mb_convert_case", B_MISC, ty_mixed, false, false);
    add("mb_detect_encoding", B_MISC, ty_mixed, false, false);
    add("mb_internal_encoding", B_MISC, ty_mixed, false, false);
    add("mb_lcfirst", B_MISC, ty_mixed, false, false);
    add("mb_list_encodings", B_MISC, ty_mixed, false, false);
    add("mb_ltrim", B_MISC, ty_mixed, false, false);
    add("mb_ord", B_MISC, ty_mixed, false, false);
    add("mb_rtrim", B_MISC, ty_mixed, false, false);
    add("mb_scrub", B_MISC, ty_mixed, false, false);
    add("mb_str_pad", B_MISC, ty_mixed, false, false);
    add("mb_str_split", B_MISC, ty_mixed, false, false);
    add("mb_strcut", B_MISC, ty_mixed, false, false);
    add("mb_strimwidth", B_MISC, ty_mixed, false, false);
    add("mb_stripos", B_MISC, ty_mixed, false, false);
    add("mb_stristr", B_MISC, ty_mixed, false, false);
    add("mb_strlen", B_MISC, ty_mixed, false, false);
    add("mb_strpos", B_MISC, ty_mixed, false, false);
    add("mb_strrchr", B_MISC, ty_mixed, false, false);
    add("mb_strripos", B_MISC, ty_mixed, false, false);
    add("mb_strrpos", B_MISC, ty_mixed, false, false);
    add("mb_strstr", B_MISC, ty_mixed, false, false);
    add("mb_strtolower", B_MISC, ty_mixed, false, false);
    add("mb_strtoupper", B_MISC, ty_mixed, false, false);
    add("mb_strwidth", B_MISC, ty_mixed, false, false);
    add("mb_substr", B_MISC, ty_mixed, false, false);
    add("mb_substr_count", B_MISC, ty_mixed, false, false);
    add("mb_trim", B_MISC, ty_mixed, false, false);
    add("mb_ucfirst", B_MISC, ty_mixed, false, false);
    add("md5_file", B_MISC, ty_mixed, false, false);
    add("metaphone", B_MISC, ty_mixed, false, false);
    add("mt_getrandmax", B_MISC, ty_mixed, false, false);
    add("natcasesort", B_MISC, ty_mixed, false, false);
    add("natsort", B_MISC, ty_mixed, false, false);
    add("ob_clean", B_MISC, ty_mixed, false, false);
    add("ob_end_clean", B_MISC, ty_mixed, false, false);
    add("ob_end_flush", B_MISC, ty_mixed, false, false);
    add("ob_flush", B_MISC, ty_mixed, false, false);
    add("ob_get_clean", B_MISC, ty_mixed, false, false);
    add("ob_get_contents", B_MISC, ty_mixed, false, false);
    add("ob_get_flush", B_MISC, ty_mixed, false, false);
    add("ob_get_length", B_MISC, ty_mixed, false, false);
    add("ob_get_level", B_MISC, ty_mixed, false, false);
    add("ob_list_handlers", B_MISC, ty_mixed, false, false);
    add("ob_start", B_MISC, ty_mixed, false, false);
    add("opendir", B_MISC, ty_mixed, false, false);
    add("pack", B_MISC, ty_mixed, false, false);
    add("parse_ini_file", B_MISC, ty_mixed, false, false);
    add("parse_ini_string", B_MISC, ty_mixed, false, false);
    add("pkg_config_all", B_MISC, ty_mixed, false, false);
    add("pkg_config_get", B_MISC, ty_mixed, false, false);
    add("pkg_config_path", B_MISC, ty_mixed, false, false);
    add("posix_access", B_MISC, ty_mixed, false, false);
    add("posix_errno", B_MISC, ty_mixed, false, false);
    add("posix_get_last_error", B_MISC, ty_mixed, false, false);
    add("posix_getcwd", B_MISC, ty_mixed, false, false);
    add("posix_getegid", B_MISC, ty_mixed, false, false);
    add("posix_geteuid", B_MISC, ty_mixed, false, false);
    add("posix_getgid", B_MISC, ty_mixed, false, false);
    add("posix_getlogin", B_MISC, ty_mixed, false, false);
    add("posix_getpgrp", B_MISC, ty_mixed, false, false);
    add("posix_getpid", B_MISC, ty_mixed, false, false);
    add("posix_getppid", B_MISC, ty_mixed, false, false);
    add("posix_getrlimit", B_MISC, ty_mixed, false, false);
    add("posix_getsid", B_MISC, ty_mixed, false, false);
    add("posix_getuid", B_MISC, ty_mixed, false, false);
    add("posix_isatty", B_MISC, ty_mixed, false, false);
    add("posix_kill", B_MISC, ty_mixed, false, false);
    add("posix_mkfifo", B_MISC, ty_mixed, false, false);
    add("posix_strerror", B_MISC, ty_mixed, false, false);
    add("posix_times", B_MISC, ty_mixed, false, false);
    add("posix_uname", B_MISC, ty_mixed, false, false);
    add("preg_filter", B_MISC, ty_mixed, false, false);
    add("preg_last_error", B_MISC, ty_mixed, false, false);
    add("preg_last_error_msg", B_MISC, ty_mixed, false, false);
    add("quoted_printable_decode", B_MISC, ty_mixed, false, false);
    add("quoted_printable_encode", B_MISC, ty_mixed, false, false);
    add("quotemeta", B_MISC, ty_mixed, false, false);
    add("readdir", B_MISC, ty_mixed, false, false);
    add("readfile", B_MISC, ty_mixed, false, false);
    add("readlink", B_MISC, ty_mixed, false, false);
    add("rewind", B_MISC, ty_mixed, false, false);
    add("rewinddir", B_MISC, ty_mixed, false, false);
    add("sha1_file", B_MISC, ty_mixed, false, false);
    add("sinh", B_MISC, ty_mixed, false, false);
    add("soundex", B_MISC, ty_mixed, false, false);
    add("spl_object_hash", B_MISC, ty_mixed, false, false);
    add("spl_object_id", B_MISC, ty_mixed, false, false);
    add("stat", B_MISC, ty_mixed, false, false);
    add("str_rot13", B_MISC, ty_mixed, false, false);
    add("strcoll", B_MISC, ty_mixed, false, false);
    add("strcspn", B_MISC, ty_mixed, false, false);
    add("strftime", B_MISC, ty_mixed, false, false);
    add("stripcslashes", B_MISC, ty_mixed, false, false);
    add("stripslashes", B_MISC, ty_mixed, false, false);
    add("strnatcasecmp", B_MISC, ty_mixed, false, false);
    add("strnatcmp", B_MISC, ty_mixed, false, false);
    add("strpbrk", B_MISC, ty_mixed, false, false);
    add("strrchr", B_MISC, ty_mixed, false, false);
    add("strspn", B_MISC, ty_mixed, false, false);
    add("strtok", B_MISC, ty_mixed, false, false);
    add("substr_compare", B_MISC, ty_mixed, false, false);
    add("symlink", B_MISC, ty_mixed, false, false);
    add("tanh", B_MISC, ty_mixed, false, false);
    add("timezone_identifiers_list", B_MISC, ty_mixed, false, false);
    add("timezone_offset_get", B_MISC, ty_mixed, false, false);
    add("tmpfile", B_MISC, ty_mixed, false, false);
    add("trigger_error", B_MISC, ty_mixed, false, false);
    add("umask", B_MISC, ty_mixed, false, false);
    add("uniqid", B_MISC, ty_mixed, false, false);
    add("unpack", B_MISC, ty_mixed, false, false);
    add("user_error", B_MISC, ty_mixed, false, false);
    add("utf8_decode", B_MISC, ty_mixed, false, false);
    add("utf8_encode", B_MISC, ty_mixed, false, false);
    add("version_compare", B_MISC, ty_mixed, false, false);
    add("vprintf", B_MISC, ty_mixed, false, false);
    add("zend_version", B_MISC, ty_mixed, false, false);

    /* Stock PHP stdlib Milestone 2 (zlib, date, iconv, mbstring, pcre) */
    add("date_add", B_MISC, ty_mixed, false, false);
    add("date_create", B_MISC, ty_mixed, false, false);
    add("date_create_from_format", B_MISC, ty_mixed, false, false);
    add("date_create_immutable", B_MISC, ty_mixed, false, false);
    add("date_create_immutable_from_format", B_MISC, ty_mixed, false, false);
    add("date_date_set", B_MISC, ty_mixed, false, false);
    add("date_diff", B_MISC, ty_mixed, false, false);
    add("date_format", B_MISC, ty_mixed, false, false);
    add("date_get_last_errors", B_MISC, ty_mixed, false, false);
    add("date_interval_create_from_date_string", B_MISC, ty_mixed, false, false);
    add("date_interval_format", B_MISC, ty_mixed, false, false);
    add("date_isodate_set", B_MISC, ty_mixed, false, false);
    add("date_modify", B_MISC, ty_mixed, false, false);
    add("date_offset_get", B_MISC, ty_mixed, false, false);
    add("date_parse_from_format", B_MISC, ty_mixed, false, false);
    add("date_sub", B_MISC, ty_mixed, false, false);
    add("date_sun_info", B_MISC, ty_mixed, false, false);
    add("date_sunrise", B_MISC, ty_mixed, false, false);
    add("date_sunset", B_MISC, ty_mixed, false, false);
    add("date_time_set", B_MISC, ty_mixed, false, false);
    add("date_timestamp_get", B_MISC, ty_mixed, false, false);
    add("date_timestamp_set", B_MISC, ty_mixed, false, false);
    add("date_timezone_get", B_MISC, ty_mixed, false, false);
    add("date_timezone_set", B_MISC, ty_mixed, false, false);
    add("deflate_add", B_MISC, ty_mixed, false, false);
    add("deflate_init", B_MISC, ty_mixed, false, false);
    add("gzclose", B_MISC, ty_mixed, false, false);
    add("gzcompress", B_MISC, ty_mixed, false, false);
    add("gzdecode", B_MISC, ty_mixed, false, false);
    add("gzdeflate", B_MISC, ty_mixed, false, false);
    add("gzencode", B_MISC, ty_mixed, false, false);
    add("gzeof", B_MISC, ty_mixed, false, false);
    add("gzfile", B_MISC, ty_mixed, false, false);
    add("gzgetc", B_MISC, ty_mixed, false, false);
    add("gzgets", B_MISC, ty_mixed, false, false);
    add("gzinflate", B_MISC, ty_mixed, false, false);
    add("gzopen", B_MISC, ty_mixed, false, false);
    add("gzpassthru", B_MISC, ty_mixed, false, false);
    add("gzputs", B_MISC, ty_mixed, false, false);
    add("gzread", B_MISC, ty_mixed, false, false);
    add("gzrewind", B_MISC, ty_mixed, false, false);
    add("gzseek", B_MISC, ty_mixed, false, false);
    add("gztell", B_MISC, ty_mixed, false, false);
    add("gzuncompress", B_MISC, ty_mixed, false, false);
    add("gzwrite", B_MISC, ty_mixed, false, false);
    add("iconv", B_MISC, ty_mixed, false, false);
    add("iconv_get_encoding", B_MISC, ty_mixed, false, false);
    add("iconv_mime_decode", B_MISC, ty_mixed, false, false);
    add("iconv_mime_decode_headers", B_MISC, ty_mixed, false, false);
    add("iconv_mime_encode", B_MISC, ty_mixed, false, false);
    add("iconv_set_encoding", B_MISC, ty_mixed, false, false);
    add("iconv_strlen", B_MISC, ty_mixed, false, false);
    add("iconv_strpos", B_MISC, ty_mixed, false, false);
    add("iconv_strrpos", B_MISC, ty_mixed, false, false);
    add("iconv_substr", B_MISC, ty_mixed, false, false);
    add("inflate_add", B_MISC, ty_mixed, false, false);
    add("inflate_get_read_len", B_MISC, ty_mixed, false, false);
    add("inflate_get_status", B_MISC, ty_mixed, false, false);
    add("inflate_init", B_MISC, ty_mixed, false, false);
    add("mb_convert_encoding", B_MISC, ty_mixed, false, false);
    add("mb_convert_kana", B_MISC, ty_mixed, false, false);
    add("mb_convert_variables", B_MISC, ty_mixed, false, false);
    add("mb_decode_mimeheader", B_MISC, ty_mixed, false, false);
    add("mb_decode_numericentity", B_MISC, ty_mixed, false, false);
    add("mb_detect_order", B_MISC, ty_mixed, false, false);
    add("mb_encode_mimeheader", B_MISC, ty_mixed, false, false);
    add("mb_encode_numericentity", B_MISC, ty_mixed, false, false);
    add("mb_encoding_aliases", B_MISC, ty_mixed, false, false);
    add("mb_ereg", B_MISC, ty_mixed, false, false);
    add("mb_ereg_match", B_MISC, ty_mixed, false, false);
    add("mb_ereg_replace", B_MISC, ty_mixed, false, false);
    add("mb_ereg_replace_callback", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_getpos", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_getregs", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_init", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_pos", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_regs", B_MISC, ty_mixed, false, false);
    add("mb_ereg_search_setpos", B_MISC, ty_mixed, false, false);
    add("mb_eregi", B_MISC, ty_mixed, false, false);
    add("mb_eregi_replace", B_MISC, ty_mixed, false, false);
    add("mb_get_info", B_MISC, ty_mixed, false, false);
    add("mb_http_input", B_MISC, ty_mixed, false, false);
    add("mb_http_output", B_MISC, ty_mixed, false, false);
    add("mb_language", B_MISC, ty_mixed, false, false);
    add("mb_output_handler", B_MISC, ty_mixed, false, false);
    add("mb_parse_str", B_MISC, ty_mixed, false, false);
    add("mb_preferred_mime_name", B_MISC, ty_mixed, false, false);
    add("mb_regex_encoding", B_MISC, ty_mixed, false, false);
    add("mb_regex_set_options", B_MISC, ty_mixed, false, false);
    add("mb_send_mail", B_MISC, ty_mixed, false, false);
    add("mb_split", B_MISC, ty_mixed, false, false);
    add("mb_strrichr", B_MISC, ty_mixed, false, false);
    add("mb_substitute_character", B_MISC, ty_mixed, false, false);
    add("ob_gzhandler", B_MISC, ty_mixed, false, false);
    add("preg_replace_callback", B_MISC, ty_mixed, false, false);
    add("preg_replace_callback_array", B_MISC, ty_mixed, false, false);
    add("readgzfile", B_MISC, ty_mixed, false, false);
    add("timezone_abbreviations_list", B_MISC, ty_mixed, false, false);
    add("timezone_location_get", B_MISC, ty_mixed, false, false);
    add("timezone_name_from_abbr", B_MISC, ty_mixed, false, false);
    add("timezone_name_get", B_MISC, ty_mixed, false, false);
    add("timezone_open", B_MISC, ty_mixed, false, false);
    add("timezone_transitions_get", B_MISC, ty_mixed, false, false);
    add("timezone_version_get", B_MISC, ty_mixed, false, false);
    add("zlib_decode", B_MISC, ty_mixed, false, false);
    add("zlib_encode", B_MISC, ty_mixed, false, false);
    add("zlib_get_coding_type", B_MISC, ty_mixed, false, false);
}

/* php-stdlib-m1:begin */
typedef struct { const char *name; int min_args; int max_args; } PhpStdMeta;
static const PhpStdMeta g_php_std_m1[] = {
    { "acosh", 1, 1 },
    { "addcslashes", 2, 2 },
    { "addslashes", 1, 1 },
    { "array_first", 1, 1 },
    { "array_last", 1, 1 },
    { "array_merge_recursive", 2, 2 },
    { "array_replace_recursive", 2, 2 },
    { "arsort", 1, 1 },
    { "asinh", 1, 1 },
    { "atanh", 1, 1 },
    { "chdir", 1, 1 },
    { "chmod", 2, 2 },
    { "clearstatcache", 0, 0 },
    { "closedir", 1, 1 },
    { "convert_uudecode", 1, 1 },
    { "convert_uuencode", 1, 1 },
    { "cosh", 1, 1 },
    { "count_chars", 1, 2 },
    { "ctype_alnum", 1, 1 },
    { "ctype_alpha", 1, 1 },
    { "ctype_cntrl", 1, 1 },
    { "ctype_digit", 1, 1 },
    { "ctype_graph", 1, 1 },
    { "ctype_lower", 1, 1 },
    { "ctype_print", 1, 1 },
    { "ctype_punct", 1, 1 },
    { "ctype_space", 1, 1 },
    { "ctype_upper", 1, 1 },
    { "ctype_xdigit", 1, 1 },
    { "date_default_timezone_get", 0, 0 },
    { "date_default_timezone_set", 1, 1 },
    { "date_parse", 1, 1 },
    { "disk_free_space", 1, 1 },
    { "disk_total_space", 1, 1 },
    { "diskfreespace", 1, 1 },
    { "error_clear_last", 0, 0 },
    { "error_get_last", 0, 0 },
    { "error_log", 1, 3 },
    { "escapeshellarg", 1, 1 },
    { "escapeshellcmd", 1, 1 },
    { "expm1", 1, 1 },
    { "extension_loaded", 1, 1 },
    { "fflush", 1, 1 },
    { "fgetcsv", 1, 4 },
    { "fileatime", 1, 1 },
    { "filectime", 1, 1 },
    { "filegroup", 1, 1 },
    { "fileinode", 1, 1 },
    { "fileowner", 1, 1 },
    { "fileperms", 1, 1 },
    { "filetype", 1, 1 },
    { "filter_has_var", 2, 2 },
    { "filter_id", 1, 1 },
    { "filter_input", 2, 3 },
    { "filter_input_array", 1, 2 },
    { "filter_list", 0, 0 },
    { "filter_var", 1, 3 },
    { "filter_var_array", 2, 2 },
    { "flock", 2, 2 },
    { "fnmatch", 2, 3 },
    { "fpassthru", 1, 1 },
    { "fpow", 2, 2 },
    { "fputcsv", 2, 4 },
    { "fputs", 2, 2 },
    { "fseek", 2, 3 },
    { "fstat", 1, 1 },
    { "ftell", 1, 1 },
    { "ftruncate", 2, 2 },
    { "function_exists", 1, 1 },
    { "gc_disable", 0, 0 },
    { "gc_enable", 0, 0 },
    { "gc_enabled", 0, 0 },
    { "gc_status", 0, 0 },
    { "get_loaded_extensions", 0, 0 },
    { "getdate", 0, 1 },
    { "gethostname", 0, 0 },
    { "getmygid", 0, 0 },
    { "getmypid", 0, 0 },
    { "getmyuid", 0, 0 },
    { "getrandmax", 0, 0 },
    { "gettimeofday", 0, 1 },
    { "gmdate", 1, 2 },
    { "gmmktime", 6, 6 },
    { "gmstrftime", 1, 2 },
    { "hash_algos", 0, 0 },
    { "hash_copy", 1, 1 },
    { "hash_file", 2, 3 },
    { "hash_final", 1, 2 },
    { "hash_hkdf", 2, 5 },
    { "hash_hmac_algos", 0, 0 },
    { "hash_hmac_file", 3, 4 },
    { "hash_init", 1, 3 },
    { "hash_pbkdf2", 4, 6 },
    { "hash_update", 2, 2 },
    { "hash_update_file", 2, 2 },
    { "hash_update_stream", 2, 3 },
    { "htmlspecialchars_decode", 1, 1 },
    { "idate", 1, 2 },
    { "inet_ntop", 1, 1 },
    { "inet_pton", 1, 1 },
    { "ini_get", 1, 1 },
    { "ini_parse_quantity", 1, 1 },
    { "ini_restore", 1, 1 },
    { "ini_set", 2, 2 },
    { "ip2long", 1, 1 },
    { "is_callable", 1, 1 },
    { "is_countable", 1, 1 },
    { "is_double", 1, 1 },
    { "is_executable", 1, 1 },
    { "is_iterable", 1, 1 },
    { "is_link", 1, 1 },
    { "is_long", 1, 1 },
    { "is_object", 1, 1 },
    { "is_resource", 1, 1 },
    { "is_writeable", 1, 1 },
    { "iterator_count", 1, 1 },
    { "iterator_to_array", 1, 1 },
    { "json_last_error", 0, 0 },
    { "json_last_error_msg", 0, 0 },
    { "json_validate", 1, 2 },
    { "key_exists", 2, 2 },
    { "link", 2, 2 },
    { "localtime", 0, 2 },
    { "log1p", 1, 1 },
    { "long2ip", 1, 1 },
    { "lstat", 1, 1 },
    { "mail", 3, 5 },
    { "mb_check_encoding", 1, 1 },
    { "mb_chr", 1, 1 },
    { "mb_convert_case", 2, 2 },
    { "mb_detect_encoding", 1, 1 },
    { "mb_internal_encoding", 0, 1 },
    { "mb_lcfirst", 1, 1 },
    { "mb_list_encodings", 0, 0 },
    { "mb_ltrim", 1, 1 },
    { "mb_ord", 1, 1 },
    { "mb_rtrim", 1, 1 },
    { "mb_scrub", 1, 1 },
    { "mb_str_pad", 2, 3 },
    { "mb_str_split", 1, 2 },
    { "mb_strcut", 2, 3 },
    { "mb_strimwidth", 3, 4 },
    { "mb_stripos", 2, 3 },
    { "mb_stristr", 2, 3 },
    { "mb_strlen", 1, 1 },
    { "mb_strpos", 2, 3 },
    { "mb_strrchr", 2, 3 },
    { "mb_strripos", 2, 3 },
    { "mb_strrpos", 2, 3 },
    { "mb_strstr", 2, 3 },
    { "mb_strtolower", 1, 1 },
    { "mb_strtoupper", 1, 1 },
    { "mb_strwidth", 1, 1 },
    { "mb_substr", 2, 3 },
    { "mb_substr_count", 2, 2 },
    { "mb_trim", 1, 1 },
    { "mb_ucfirst", 1, 1 },
    { "md5_file", 1, 2 },
    { "metaphone", 1, 1 },
    { "mt_getrandmax", 0, 0 },
    { "natcasesort", 1, 1 },
    { "natsort", 1, 1 },
    { "ob_clean", 0, 0 },
    { "ob_end_clean", 0, 0 },
    { "ob_end_flush", 0, 0 },
    { "ob_flush", 0, 0 },
    { "ob_get_clean", 0, 0 },
    { "ob_get_contents", 0, 0 },
    { "ob_get_flush", 0, 0 },
    { "ob_get_length", 0, 0 },
    { "ob_get_level", 0, 0 },
    { "ob_list_handlers", 0, 0 },
    { "ob_start", 0, 1 },
    { "opendir", 1, 1 },
    { "pack", 1, 4 },
    { "parse_ini_file", 1, 2 },
    { "parse_ini_string", 1, 2 },
    { "pkg_config_all", 1, 1 },
    { "pkg_config_get", 2, 3 },
    { "pkg_config_path", 1, 2 },
    { "posix_access", 1, 2 },
    { "posix_errno", 0, 0 },
    { "posix_get_last_error", 0, 0 },
    { "posix_getcwd", 0, 0 },
    { "posix_getegid", 0, 0 },
    { "posix_geteuid", 0, 0 },
    { "posix_getgid", 0, 0 },
    { "posix_getlogin", 0, 0 },
    { "posix_getpgrp", 0, 0 },
    { "posix_getpid", 0, 0 },
    { "posix_getppid", 0, 0 },
    { "posix_getrlimit", 0, 0 },
    { "posix_getsid", 0, 1 },
    { "posix_getuid", 0, 0 },
    { "posix_isatty", 1, 1 },
    { "posix_kill", 2, 2 },
    { "posix_mkfifo", 1, 2 },
    { "posix_strerror", 1, 1 },
    { "posix_times", 0, 0 },
    { "posix_uname", 0, 0 },
    { "preg_filter", 3, 3 },
    { "preg_last_error", 0, 0 },
    { "preg_last_error_msg", 0, 0 },
    { "quoted_printable_decode", 1, 1 },
    { "quoted_printable_encode", 1, 1 },
    { "quotemeta", 1, 1 },
    { "readdir", 1, 1 },
    { "readfile", 1, 1 },
    { "readlink", 1, 1 },
    { "rewind", 1, 1 },
    { "rewinddir", 1, 1 },
    { "sha1_file", 1, 2 },
    { "sinh", 1, 1 },
    { "soundex", 1, 1 },
    { "spl_object_hash", 1, 1 },
    { "spl_object_id", 1, 1 },
    { "stat", 1, 1 },
    { "str_rot13", 1, 1 },
    { "strcoll", 2, 2 },
    { "strcspn", 2, 3 },
    { "strftime", 1, 2 },
    { "stripcslashes", 1, 1 },
    { "stripslashes", 1, 1 },
    { "strnatcasecmp", 2, 2 },
    { "strnatcmp", 2, 2 },
    { "strpbrk", 2, 2 },
    { "strrchr", 2, 2 },
    { "strspn", 2, 3 },
    { "strtok", 1, 2 },
    { "substr_compare", 3, 5 },
    { "symlink", 2, 2 },
    { "tanh", 1, 1 },
    { "timezone_identifiers_list", 0, 0 },
    { "timezone_offset_get", 0, 0 },
    { "tmpfile", 0, 0 },
    { "trigger_error", 1, 2 },
    { "umask", 0, 1 },
    { "uniqid", 0, 2 },
    { "unpack", 2, 2 },
    { "user_error", 1, 2 },
    { "utf8_decode", 1, 1 },
    { "utf8_encode", 1, 1 },
    { "version_compare", 2, 3 },
    { "vprintf", 2, 2 },
    { "zend_version", 0, 0 },
/* php-stdlib-m2:begin */
    { "date_add", 2, 2 },
    { "date_create", 0, 2 },
    { "date_create_from_format", 2, 3 },
    { "date_create_immutable", 0, 2 },
    { "date_create_immutable_from_format", 2, 3 },
    { "date_date_set", 4, 4 },
    { "date_diff", 2, 3 },
    { "date_format", 2, 2 },
    { "date_get_last_errors", 0, 0 },
    { "date_interval_create_from_date_string", 1, 1 },
    { "date_interval_format", 2, 2 },
    { "date_isodate_set", 3, 4 },
    { "date_modify", 2, 2 },
    { "date_offset_get", 1, 1 },
    { "date_parse_from_format", 2, 2 },
    { "date_sub", 2, 2 },
    { "date_sun_info", 3, 3 },
    { "date_sunrise", 1, 6 },
    { "date_sunset", 1, 6 },
    { "date_time_set", 3, 5 },
    { "date_timestamp_get", 1, 1 },
    { "date_timestamp_set", 2, 2 },
    { "date_timezone_get", 1, 1 },
    { "date_timezone_set", 2, 2 },
    { "deflate_add", 2, 3 },
    { "deflate_init", 1, 2 },
    { "gzclose", 1, 1 },
    { "gzcompress", 1, 2 },
    { "gzdecode", 1, 2 },
    { "gzdeflate", 1, 2 },
    { "gzencode", 1, 3 },
    { "gzeof", 1, 1 },
    { "gzfile", 1, 1 },
    { "gzgetc", 1, 1 },
    { "gzgets", 1, 2 },
    { "gzinflate", 1, 2 },
    { "gzopen", 2, 2 },
    { "gzpassthru", 1, 1 },
    { "gzputs", 2, 3 },
    { "gzread", 2, 2 },
    { "gzrewind", 1, 1 },
    { "gzseek", 2, 3 },
    { "gztell", 1, 1 },
    { "gzuncompress", 1, 2 },
    { "gzwrite", 2, 3 },
    { "iconv", 3, 3 },
    { "iconv_get_encoding", 0, 1 },
    { "iconv_mime_decode", 1, 3 },
    { "iconv_mime_decode_headers", 1, 3 },
    { "iconv_mime_encode", 2, 3 },
    { "iconv_set_encoding", 2, 2 },
    { "iconv_strlen", 1, 2 },
    { "iconv_strpos", 2, 4 },
    { "iconv_strrpos", 2, 3 },
    { "iconv_substr", 2, 4 },
    { "inflate_add", 2, 3 },
    { "inflate_get_read_len", 1, 1 },
    { "inflate_get_status", 1, 1 },
    { "inflate_init", 1, 2 },
    { "mb_convert_encoding", 2, 3 },
    { "mb_convert_kana", 1, 3 },
    { "mb_convert_variables", 3, 4 },
    { "mb_decode_mimeheader", 1, 1 },
    { "mb_decode_numericentity", 2, 3 },
    { "mb_detect_order", 0, 1 },
    { "mb_encode_mimeheader", 1, 3 },
    { "mb_encode_numericentity", 2, 4 },
    { "mb_encoding_aliases", 1, 1 },
    { "mb_ereg", 2, 2 },
    { "mb_ereg_match", 2, 3 },
    { "mb_ereg_replace", 3, 4 },
    { "mb_ereg_replace_callback", 3, 4 },
    { "mb_ereg_search", 0, 2 },
    { "mb_ereg_search_getpos", 0, 0 },
    { "mb_ereg_search_getregs", 0, 0 },
    { "mb_ereg_search_init", 1, 3 },
    { "mb_ereg_search_pos", 0, 2 },
    { "mb_ereg_search_regs", 0, 2 },
    { "mb_ereg_search_setpos", 1, 1 },
    { "mb_eregi", 2, 2 },
    { "mb_eregi_replace", 3, 4 },
    { "mb_get_info", 0, 1 },
    { "mb_http_input", 0, 1 },
    { "mb_http_output", 0, 1 },
    { "mb_language", 0, 1 },
    { "mb_output_handler", 2, 2 },
    { "mb_parse_str", 1, 1 },
    { "mb_preferred_mime_name", 1, 1 },
    { "mb_regex_encoding", 0, 1 },
    { "mb_regex_set_options", 0, 1 },
    { "mb_send_mail", 3, 5 },
    { "mb_split", 2, 3 },
    { "mb_strrichr", 2, 3 },
    { "mb_substitute_character", 0, 1 },
    { "ob_gzhandler", 2, 2 },
    { "preg_replace_callback", 3, 4 },
    { "preg_replace_callback_array", 2, 3 },
    { "readgzfile", 1, 1 },
    { "timezone_abbreviations_list", 0, 0 },
    { "timezone_location_get", 1, 1 },
    { "timezone_name_from_abbr", 1, 3 },
    { "timezone_name_get", 1, 1 },
    { "timezone_open", 1, 1 },
    { "timezone_transitions_get", 1, 3 },
    { "timezone_version_get", 0, 0 },
    { "zlib_decode", 1, 2 },
    { "zlib_encode", 2, 3 },
    { "zlib_get_coding_type", 0, 0 },
/* php-stdlib-m2:end */
};
int builtin_php_min_args(const char *name) {
    for (size_t i = 0; i < sizeof(g_php_std_m1) / sizeof(g_php_std_m1[0]); i++) {
        if (strcmp(g_php_std_m1[i].name, name) == 0) {
            return g_php_std_m1[i].max_args > g_php_std_m1[i].min_args ? g_php_std_m1[i].min_args : 0;
        }
    }
    return 0;
}
int builtin_php_max_args(const char *name) {
    for (size_t i = 0; i < sizeof(g_php_std_m1) / sizeof(g_php_std_m1[0]); i++) {
        if (strcmp(g_php_std_m1[i].name, name) == 0) {
            return g_php_std_m1[i].max_args > g_php_std_m1[i].min_args ? g_php_std_m1[i].max_args : -1;
        }
    }
    return -1;
}
/* php-stdlib-m1:end */


const Builtin *builtin_lookup(const char *name) {
    for (size_t i = 0; i < tbl_len; i++)
        if (tbl[i].name == intern(name)) return &tbl[i];
    return NULL;
}
