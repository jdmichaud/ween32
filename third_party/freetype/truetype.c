/* The TrueType driver of FreeType, with three of its files replaced by
 * the ones beside this one (see README.md). The others are found in the
 * sources of FreeType, which the build puts on the include path. */
#define FT_MAKE_OPTION_SINGLE_OBJECT

#include "ttdriver.c"
#include "ttgload.c"
#include "ttgxvar.c"
#include "ttinterp.c"
#include "ttobjs.c"
#include "ttpload.c"
