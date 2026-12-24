/* hot.lds — GNU ld hot-cold text layout for 2 MiB THP .text.hot remapping.
 *
 * Aligns .text.hot to 0x200000 (2 MiB) and pads __hot_text_end to 0x200000 so
 * [__hot_text_start, __hot_text_end) is an exclusive 2 MiB-aligned virtual
 * window containing all hot compiled + PGO-hot runtime/SQLite code.
 * Cold .text.unlikely (including hp_mlock_hot_text's out-of-window mremap
 * trampoline!) is placed strictly AFTER __hot_text_end.
 */
SECTIONS
{
  .text.hot ALIGN(0x200000) : ALIGN(0x200000)
  {
    PROVIDE(__hot_text_start = .);
    *(.text.hot .text.hot.*)
    *(.text.startup .text.startup.*)
    *(.text)
    *(.text.[!eu]*)
    *(.text.e[!x]* .text.ex[!i]* .text.exi[!t]* .text.exit[!.]*)
    *(.text.u[!n]* .text.un[!l]* .text.unl[!i]* .text.unli[!k]* .text.unlik[!e]* .text.unlike[!l]* .text.unlikel[!y]* .text.unlikely[!.]*)
    . = ALIGN(0x200000);
    PROVIDE(__hot_text_end = .);
  }
  .text.cold :
  {
    *(.text.unlikely .text.unlikely.*)
    *(.text.exit .text.exit.*)
  }
}
INSERT BEFORE .text;
