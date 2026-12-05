/* Bootstrap needs only short-name, sequential, read-only access to q9boot. */
#undef FF_FS_READONLY
#define FF_FS_READONLY 1
#undef FF_FS_MINIMIZE
#define FF_FS_MINIMIZE 3
#undef FF_USE_CHMOD
#define FF_USE_CHMOD 0
#undef FF_USE_LFN
#define FF_USE_LFN 0
#undef FF_FS_LOCK
#define FF_FS_LOCK 0
