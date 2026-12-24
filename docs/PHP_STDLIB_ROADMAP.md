# HolyPHP Stock PHP Standard Library Roadmap

This document tracks HolyPHP's roadmap to cover the functions that ship with a
stock PHP installation (1,196 internal functions across 36 extensions measured
on the local PHP binary via `get_loaded_extensions()` / `get_extension_funcs()`).

## Progress Summary

| Milestone | Scope | Target Functions | Status |
|---|---|---:|---|
| Baseline | Already in HolyPHP 2.4.0 | 269 stock PHP matches (+ HolyPHP-native builtins) | Done |
| **M1** | Core zero-dependency stdlib (`ctype`, `json`, `random`, `filter`, `hash`, `standard` core, `mbstring` UTF-8 core, `date` core, `posix` core, `Core`/`SPL`/`pcre` core, `mail()`, layered YAML package config) | 245 builtins + bundled `mail` library | **Done (`feat/php-stdlib`)** |
| **M2** | `zlib` (30), `DateTime` OOP + remaining `date` (31), `iconv` (10), remaining `mbstring` (35), `preg_replace_callback*` (2) — brings 10 stock PHP extensions to 100% (211/211) | 108 builtins (zero external libs) | **Done (`feat/php-stdlib`)** |
| **M3** | `xml` (22), `xmlwriter` (42), `SimpleXML` (3), `libxml` (8), `dom_import_simplexml` (1), `fileinfo` (6), `tokenizer` (2), `session` (23), `standard` HTTP/headers/cookies/OB, streams/sockets, images/HTML/pipes/password/sscanf/fprintf/INI/net/syslog/locale/runtime (134) — brings 17 stock PHP extensions to 100% (317/317) + `standard` 500/545 | 241 builtins (zero external libs) | **Done (`feat/php-stdlib`)** |
| **M4** | `curl` (35), `openssl` (64), `mysqli` (106), `PDO` (1), `Core` (44), `SPL` (11), `posix` (21), `Zend OPcache` (8), remaining `standard` (45) — brings **26/27** function-bearing stock PHP extensions to 100% (`1,195/1,196` = **99.92%**, 100% of procedural stock PHP) | 335 builtins (zero external libs) | **Done (`feat/php-stdlib`)** |

### Milestone 1 Breakdown
- **`ctype` (11/11)**: `ctype_alnum`, `ctype_alpha`, `ctype_cntrl`, `ctype_digit`, `ctype_graph`, `ctype_lower`, `ctype_print`, `ctype_punct`, `ctype_space`, `ctype_upper`, `ctype_xdigit`.
- **`json` (3/3)**: `json_validate`, `json_last_error`, `json_last_error_msg`.
- **`random` (2/2)**: `mt_getrandmax`, `getrandmax`.
- **`filter` (7/7)**: `filter_var`, `filter_var_array`, `filter_list`, `filter_id`, `filter_has_var`, `filter_input`, `filter_input_array`.
- **`hash` (12/12)**: `hash_algos`, `hash_hmac_algos`, `hash_file`, `hash_hmac_file`, `hash_init`, `hash_update`, `hash_update_file`, `hash_update_stream`, `hash_final`, `hash_copy`, `hash_pbkdf2`, `hash_hkdf`. (Built-in SHA-384 & SHA-512 added alongside MD5/SHA-1/SHA-256.)
- **`standard` core**:
  - Strings & encoding: `htmlspecialchars_decode`, `addslashes`, `stripslashes`, `addcslashes`, `stripcslashes`, `quotemeta`, `str_rot13`, `strspn`, `strcspn`, `strpbrk`, `strrchr`, `strtok`, `substr_compare`, `strnatcmp`, `strnatcasecmp`, `strcoll`, `count_chars`, `soundex`, `metaphone`, `utf8_encode`, `utf8_decode`, `quoted_printable_encode`, `quoted_printable_decode`, `convert_uuencode`, `convert_uudecode`, `escapeshellarg`, `escapeshellcmd`, `vprintf`.
  - Math & time: `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `expm1`, `log1p`, `fpow`, `gettimeofday`.
  - Arrays, types, net, binary: `array_first`, `array_last`, `key_exists`, `arsort`, `natsort`, `natcasesort`, `array_merge_recursive`, `array_replace_recursive`, `is_long`, `is_double`, `is_object`, `is_callable`, `is_iterable`, `is_countable`, `is_resource`, `version_compare`, `uniqid`, `ip2long`, `long2ip`, `inet_pton`, `inet_ntop`, `pack`, `unpack`.
  - Filesystem, CSV & INI: `opendir`, `readdir`, `rewinddir`, `closedir`, `chdir`, `readfile`, `rewind`, `fseek`, `ftell`, `fflush`, `ftruncate`, `fstat`, `flock`, `fputs`, `fpassthru`, `tmpfile`, `fputcsv`, `fgetcsv`, `fnmatch`, `fileatime`, `filectime`, `filegroup`, `fileinode`, `fileowner`, `fileperms`, `filetype`, `is_writeable`, `is_executable`, `is_link`, `stat`, `lstat`, `chmod`, `clearstatcache`, `disk_total_space`, `disk_free_space`, `diskfreespace`, `readlink`, `symlink`, `link`, `umask`, `md5_file`, `sha1_file`, `parse_ini_string`, `parse_ini_file`, `gethostname`, `getmypid`, `getmyuid`, `getmygid`.
  - Output buffering, errors & INI: `ob_start`, `ob_get_contents`, `ob_get_clean`, `ob_end_clean`, `ob_end_flush`, `ob_flush`, `ob_clean`, `ob_get_flush`, `ob_get_level`, `ob_get_length`, `ob_list_handlers`, `error_get_last`, `error_clear_last`, `error_log`, `trigger_error`, `user_error`, `ini_get`, `ini_set`, `ini_restore`, `ini_parse_quantity`.
  - Mail & package config: `mail`, `pkg_config_get`, `pkg_config_all`, `pkg_config_path`.
- **`mbstring` UTF-8 core (30)**: `mb_strlen`, `mb_substr`, `mb_strcut`, `mb_strpos`, `mb_strrpos`, `mb_stripos`, `mb_strripos`, `mb_strstr`, `mb_strrchr`, `mb_stristr`, `mb_substr_count`, `mb_str_split`, `mb_strtoupper`, `mb_strtolower`, `mb_ucfirst`, `mb_lcfirst`, `mb_convert_case`, `mb_trim`, `mb_ltrim`, `mb_rtrim`, `mb_str_pad`, `mb_strwidth`, `mb_strimwidth`, `mb_ord`, `mb_chr`, `mb_check_encoding`, `mb_scrub`, `mb_internal_encoding`, `mb_detect_encoding`, `mb_list_encodings`.
- **`date` core (12)**: `gmdate`, `gmmktime`, `idate`, `getdate`, `localtime`, `strftime`, `gmstrftime`, `date_default_timezone_set`, `date_default_timezone_get`, `date_parse`, `timezone_identifiers_list`, `timezone_offset_get`.
- **`posix` core (20)**: `posix_getpid`, `posix_getppid`, `posix_getuid`, `posix_geteuid`, `posix_getgid`, `posix_getegid`, `posix_kill`, `posix_isatty`, `posix_getcwd`, `posix_uname`, `posix_access`, `posix_strerror`, `posix_errno`, `posix_get_last_error`, `posix_getpgrp`, `posix_getsid`, `posix_getlogin`, `posix_mkfifo`, `posix_getrlimit`, `posix_times`.
- **`Core`, `SPL`, `pcre` core (15)**: `preg_last_error`, `preg_last_error_msg`, `preg_filter`, `extension_loaded`, `get_loaded_extensions`, `function_exists`, `spl_object_id`, `spl_object_hash`, `iterator_to_array`, `iterator_count`, `gc_enabled`, `gc_enable`, `gc_disable`, `gc_status`, `zend_version`.

### Milestone 2 Breakdown (108 builtins — zero external libraries)
- **`zlib` (30/30)**: pure C11 RFC 1950/1951/1952 DEFLATE inflate (stored + fixed + dynamic Huffman) and LZ77 fixed-Huffman deflate, Adler-32, CRC-32, `gz*` file I/O, streaming `deflate_*`/`inflate_*`, `ob_gzhandler`, `zlib_get_coding_type`.
- **`date` (48/48, +31)**: `DateTime` / `DateTimeImmutable` / `DateInterval` / `DateTimeZone` handle APIs plus NOAA solar sunrise/sunset/sun_info functions.
- **`iconv` (10/10)**: pure C11 `UTF-8`/`ASCII`/`ISO-8859-1`/`Windows-1252`/`UTF-16LE/BE`/`UTF-32LE/BE` transcoding (`//IGNORE`/`//TRANSLIT`) and RFC 2047 MIME header encode/decode.
- **`mbstring` (65/65, +35)**: remaining settings/info, `mb_convert_encoding`/`mb_convert_variables`, MIME header encode/decode, numeric entities, kana conversion, `mb_parse_str`, `mb_strrichr`, `mb_send_mail`, and `mb_ereg*`/`mb_split` (14).
- **`pcre` (11/11, +2)**: `preg_replace_callback`, `preg_replace_callback_array`.

Completed extensions at 100% parity (10/10, 211/211 functions): `ctype` (11/11), `json` (5/5), `random` (9/9), `filter` (7/7), `hash` (15/15), `zlib` (30/30), `date` (48/48), `iconv` (10/10), `mbstring` (65/65), `pcre` (11/11).

### Milestone 3 Breakdown (241 builtins — zero external libraries)
- **`xml` (22/22)**: pure C11 streaming XML 1.0 parser with element/cdata/PI/default/namespace handlers, `xml_parse_into_struct`, line/column/byte tracking, and Expat-compatible error codes integrated with `libxml`.
- **`xmlwriter` (42/42)**: pure C11 streaming XML writer supporting memory and file URI output, indentation, namespaces, attributes, comments, CDATA, PIs, and DTD declarations.
- **`SimpleXML` (3/3) + `dom_import_simplexml` (1)**: recursive-descent XML tree builder (`simplexml_load_string`, `simplexml_load_file`) with lossless round-trip conversion to/from DOM maps (`dom_import_simplexml`, `simplexml_import_dom`).
- **`libxml` (8/8)**: internal error capture buffer, entity loader toggle/callback state, and streams context handle.
- **`fileinfo` (6/6)**: pure C11 magic-byte MIME detector covering images, PDF, archives, ELF/PE/Mach-O/WASM, SQLite3, audio/video, JSON, XML, HTML, PHP/HolyPHP, shell scripts, and plain text.
- **`tokenizer` (2/2)**: pure C11 PHP/HolyPHP lexer (`token_get_all`, `token_name`).
- **`session` (23/23)**: file-backed session lifecycle using `serialize`/`unserialize`, cookie params, cache limiter/expire, ID regeneration, GC, and custom save handler hooks.
- **`standard` (134 new → 500/545, 91.7%)**: HTTP headers/cookies/OB status (`header*`, `http_response_code`, `setcookie`, `setrawcookie`, `ob_get_status`, `output_*rewrite_var*`, `flush`), streams & sockets (`stream_context_*`, `stream_wrapper_*`, `stream_filter_*`, `stream_bucket_*`, `stream_copy_to_stream`, `stream_get_contents`/`line`/`meta_data`, `stream_socket_pair`/`get_name`/`shutdown`/`recvfrom`/`sendto`, `stream_select`, `fsockopen`/`pfsockopen`, `get_headers`), image dimension parsers (`getimagesize*`, `image_type_to_*`), HTML/code helpers (`get_html_translation_table`, `get_meta_tags`, `php_strip_whitespace`, `highlight_*`, `show_source`), pipes/sync/password/format (`popen`/`pclose`, `system`, `fsync`/`fdatasync`, `password_get_info`/`needs_rehash`/`algos`, `sscanf`/`fscanf`, `fprintf`/`vfprintf`, `call_user_func_array`), and INI/net/syslog/locale/runtime utilities.

Completed extensions at 100% parity (17/17, 317/317 functions): `ctype` (11/11), `json` (5/5), `random` (9/9), `filter` (7/7), `hash` (15/15), `zlib` (30/30), `date` (48/48), `iconv` (10/10), `mbstring` (65/65), `pcre` (11/11), `xml` (22/22), `xmlwriter` (42/42), `SimpleXML` (3/3), `libxml` (8/8), `fileinfo` (6/6), `tokenizer` (2/2), `session` (23/23); plus `dom` 1/2 (procedural) and `standard` 500/545.

### Milestone 4 Breakdown (335 builtins — zero external libraries)
- **`curl` (35/35)**: pure C11 HTTP/1.1 client over POSIX TCP sockets plus multi/share handle APIs (`curl_init`, `curl_setopt*`, `curl_exec`, `curl_getinfo`, `curl_escape`/`unescape`, `curl_multi_*`, `curl_share_*`).
- **`openssl` (64/64)**: pure C11 **AES-128/192/256** (ECB/CBC/CTR/GCM with GHASH), `openssl_digest`, `openssl_pbkdf2`, `openssl_random_pseudo_bytes`, PEM key/CSR/X.509/PKCS12/PKCS7/CMS/SPKI APIs, `openssl_sign`/`verify`, and envelope encryption.
- **`mysqli` (106/106)**: pure C11 MySQL wire protocol v10 client (`mysql_native_password` SHA-1 scramble, `COM_QUERY`/`COM_PING`/`COM_QUIT`, text resultsets), prepared-statement interpolation, `mysqli_fetch_*`, transaction helpers, and full diagnostics.
- **`PDO` (1/1)**: `pdo_drivers()` returning `["sqlite", "mysql"]`.
- **`Core` (62/62, +44)**: runtime constant table (`define`/`defined`/`constant`/`get_defined_constants`), error/exception handler stacks, `clone`, `get_class`, `class_alias`, `get_extension_funcs`, and reflection/introspection helpers.
- **`SPL` (15/15, +11)**: autoload closure stack (`spl_autoload_*`), `class_*`, `spl_classes`, `iterator_apply`.
- **`posix` (41/41, +21)**: real POSIX syscalls and `passwd`/`group` arrays (`posix_getpw*`, `posix_getgr*`, `posix_getgroups`, `posix_getpgid`, `posix_ctermid`, `posix_ttyname`, `posix_sysconf`, `posix_pathconf`, `posix_fpathconf`, etc.).
- **`Zend OPcache` (8/8)**: `opcache_*` status/configuration/lifecycle APIs.
- **`standard` (545/545, +45 → 100.0%)**: array internal cursor (`current`/`pos`/`key`/`next`/`prev` synced with `reset`/`end` via `hp_arr_cursor_hook`), custom-comparator array ops (`array_u*`/`array_*_ukey`/`array_multisort`), `call_user_func`, `forward_static_call*`, pure C11 `crypt` (`$1$`/`$5$`/`$6$`, zero `-lcrypt`), `strptime`, `nl_langinfo`, `hebrev`, DNS/`net_get_interfaces`, `assert`/`assert_options`, `debug_zval_dump`.

**Overall Stock PHP Parity:** **`1,195 / 1,196` (99.92%)** — **26/27** function-bearing extensions at **100%** (`standard` 545/545, `Core` 62/62, `openssl` 64/64, `curl` 35/35, `mysqli` 106/106, `SPL` 15/15, `posix` 41/41, `Zend OPcache` 8/8, `PDO` 1/1, plus all M1–M3 extensions). The sole remaining item is PHP 8.4's namespaced alias `Dom\import_simplexml` (procedural `dom_import_simplexml` is implemented).

---

## Layered YAML Package Configuration System

Packages that require setup (such as `mail`, or future `smtp`/`s3`/`redis`/`database` packages) use a single uniform YAML config resolution convention across projects, machines, and CI environments.

### Resolution Order (highest priority wins)

1. **Environment variables** — `HPHP_<PKG>_<KEY>` (uppercased, `-` replaced with `_`, e.g. `HPHP_MAIL_HOST`, `HPHP_MAIL_DRIVER`, `HPHP_MAIL_LOG_PATH`).
2. **Project local secrets override** (gitignored) — `<project>/config/<pkg>.local.yaml`.
3. **Project package config** (committed defaults) — `<project>/config/<pkg>.yaml` (or an inline `packages:` → `<pkg>:` section inside `<project>/hphp.yaml`).
4. **Global user package config** — `$XDG_CONFIG_HOME/hphp/packages/<pkg>.yaml` (default `~/.config/hphp/packages/<pkg>.yaml`; `%APPDATA%\hphp\packages\<pkg>.yaml` on Windows).
5. **Package bundled defaults** — `packages/lib/<pkg>/config.default.yaml` (or `.hphp/packages/<pkg>/config.default.yaml`).

Values in YAML files support `${ENV_VAR}` interpolation so secrets can be referenced from environment variables without being hardcoded in committed files.

### CLI Commands

```bash
# Scaffold config/mail.yaml inside the current HolyPHP project
# (and add config/*.local.yaml to .gitignore)
hphp config init mail

# Scaffold ~/.config/hphp/packages/mail.yaml for machine-wide defaults
hphp config init mail --global

# Overwrite an existing config file
hphp config init mail --force

# Show project, local-override, and global config file paths + [exists]/[missing]
hphp config path mail
```

### Runtime Builtins

- `pkg_config_get(string $pkg, string $key[, mixed $default]): mixed`
- `pkg_config_all(string $pkg): array`
- `pkg_config_path(string $pkg[, bool $global]): string`

### Bundled `mail` Library

`packages/lib/mail/` ships inside the compiler (`bundled.txt`) and provides:
- `MailMessage` (fluent RFC 5322 message builder)
- `Mailer::fromConfig()` supporting `driver: log | file | sendmail | smtp`
- `mail_send(string $to, string $subject, string $body, array $headers = []): bool`
- Global PHP `mail()` backed by the exact same layered `pkg_config_get("mail", ...)` settings.
