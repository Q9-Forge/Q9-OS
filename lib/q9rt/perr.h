#ifndef Q9_NATIVE_PERR_H
#define Q9_NATIVE_PERR_H
static inline int32_t q9_native_perr(uint32_t path, uint32_t error)
{
    int32_t rc = (int32_t)call4(Q9A_I_SETSTT, path, Q9A_SS_PERR, (uintptr_t)&error, sizeof(error)).value;
    return rc < 0 ? rc : 0;
}
#endif
