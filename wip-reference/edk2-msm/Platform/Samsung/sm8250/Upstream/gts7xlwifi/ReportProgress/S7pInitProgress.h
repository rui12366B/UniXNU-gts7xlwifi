#ifndef S7P_INIT_PROGRESS_H
#define S7P_INIT_PROGRESS_H
#include <Library/ReportStatusCodeLib.h>
VOID S7pReportInitProgress (EFI_STATUS_CODE_TYPE Type, EFI_STATUS_CODE_VALUE Value,
                           CONST VOID *ExtendedData, UINTN ExtendedDataSize);
#endif
