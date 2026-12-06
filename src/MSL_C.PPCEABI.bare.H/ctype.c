#include "PowerPC_EABI_Support/Msl/MSL_C/MSL_Common/ctype.h"

extern unsigned char __lower_map[256];

int tolower(int __c)
{
	return __c == -1 ? -1 : __lower_map[(unsigned char)__c];
}
