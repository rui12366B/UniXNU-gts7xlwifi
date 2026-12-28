/** Visible boot progress only; no persistent record or UEFI service. */
#ifndef S7P_EARLY_PROGRESS_H
#define S7P_EARLY_PROGRESS_H
#include <Base.h>
VOID S7pEarlyProgressShow (CONST CHAR8 *Phase, CONST CHAR8 *Who,
                          CONST CHAR8 *Identity, CONST CHAR8 *Detail);
// S7P FAULT APPEND DECL BEGIN
VOID S7pEarlyProgressAppendRow (UINTN Row, CONST CHAR8 *Text);
// S7P FAULT APPEND DECL END
#endif
