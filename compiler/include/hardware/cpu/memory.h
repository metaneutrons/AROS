
/* PAGE_SHIFT determines the page size */
#include <aros/pagesize.h>
#define PAGE_SHIFT	AROS_PAGE_SHIFT
#define PAGE_SIZE	AROS_PAGE_SIZE
#define PAGE_MASK	(~(PAGE_SIZE-1))

#define FIXADDR_TOP	(0xfffff000UL)