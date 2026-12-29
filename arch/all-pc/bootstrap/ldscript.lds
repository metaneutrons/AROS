/* Keep protected zero-initialized tables in their own load segment so
 * their memory size does not push the Multiboot headers beyond the search window.
 * Preserve the existing bootstrap addresses and executable image permissions.
 */
PHDRS
{
    tables PT_LOAD FLAGS(6);
    image PT_LOAD FLAGS(7);
}

SECTIONS
{
    . = 0x00100000;

    .tables :
    {
	*(.aros.tables)
    } :tables
    
    _prot_lo = . ;
    
    .bsstables :
    {
	*(.bss.aros.tables)
    } :tables
    
    _prot_hi = . ;
    
    .text ALIGN(4096) :
    {
        *(.aros.startup)
        *(.text)
        *(.text.*)
        *(.stub)
        *(.gnu.warning)
        *(.gnu.linkonce.t.*)
    } :image = 0x90909090

    .rodata ALIGN(0x10) :
    {
        *(.rodata)
        *(.rodata.*)
        *(.gnu.linkonce.r.*)
    }
    .rodata1 : { *(.rodata1) }

    .sdata2 : { *(.sdata2) *(.sdata2.*) *(.gnu.linkonce.s2.*) }
    .sbss2  : { *(.sbss2) *(.sbss2.*) *(.gnu.linkonce.sb2.*) }

    .data ALIGN(0x10) :
    {
        *(.data)
        *(.data.*)
        *(.gnu.linkonce.d.*)
    }

    .data1              : { *(.data1) }
    .eh_frame           : { KEEP (*(.eh_frame)) }
    .gcc_except_table   : { *(.gcc_except_table) }

    .sdata ALIGN(0x10) :
    {
        *(.sdata)
        *(.sdata.*)
        *(.gnu.linkonce.s.*)
    }

    .sbss ALIGN(0x10) :
    {
        *(.sbss)
        *(.sbss.*)
        *(.gnu.linkonce.sb.*)
        *(.scommon)
    }

    .bss ALIGN(0x10) :
    {
        *(.bss)
        *(.bss.*)
        *(.gnu.linkonce.b.*)
        *(COMMON)
    }

    _end = . ;
}

