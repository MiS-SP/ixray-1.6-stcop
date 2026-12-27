#include <windows.h>

// TracyClient loads before xrCore and owns both threads that resolve symbols.
static SRWLOCK g_DbgHelpLock = SRWLOCK_INIT;

extern "C" void IxrTracyDbgHelpInit()
{
	// Offline symbol resolution can skip this hook, so the lock is statically initialized.
}

extern "C" void IxrTracyDbgHelpLock()
{
	AcquireSRWLockExclusive(&g_DbgHelpLock);
}

extern "C" void IxrTracyDbgHelpUnlock()
{
	ReleaseSRWLockExclusive(&g_DbgHelpLock);
}
