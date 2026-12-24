#pragma once

#if 0

#include "SerializationCore.h"

#else

// The archive's namespace provides ArchiveDumpField via argument-dependent lookup.
#define ArchiveDump(archive, data) ArchiveDumpField((archive), (data))
#define ArchiveDumpNVP(archive, data) ArchiveDumpField((archive), #data, (data))
#define ArchiveDumpNamed(archive, name, data) ArchiveDumpField((archive), (name), (data))

#endif
