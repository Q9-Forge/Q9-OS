/* SCF-backed system path operations. Included by ioman.c. */
static Q9IOMAN_Status term_open(void *ctx, const char *name, Q9IOMAN_u16 mode, Q9IOMAN_u16 *path)
{
    struct console_device *console=ctx;
    struct state *s=console->owner;
    const char *expected = console->name;
    unsigned int i;
    for (i = 0; expected[i] && expected[i] == name[i]; i++);
    if (expected[i] || name[i]) return status(s, -215);
    if (s->opening_mode & (Q9A_MODE_SHARE | Q9A_MODE_EXEC)) return Q9IOMAN_E_WRONG_MODE;
    if (mode == 0x1000) mode = (uint16_t)console->mode;
    if (!mode || (mode & ~console->mode)) return Q9IOMAN_E_WRONG_MODE;
    for (i = 0; i < PATHS && console->used[i]; i++);
    if (i == PATHS) return Q9IOMAN_E_NO_PATH_SLOTS;
    int n = s->deps.console.open(console->manager_state, i, mode);
    if (n < 0) return status(s, n);
    console->used[i] = 1; *path = (uint16_t)i; return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_close(void *ctx, Q9IOMAN_u16 path)
{
    struct console_device *console=ctx;
    struct state *s=console->owner;
    int n = s->deps.console.close(console->manager_state, path);
    console->used[path] = 0;
    if (n < 0) s->error = n;
    return Q9IOMAN_OK;
}
static Q9IOMAN_Status term_operate(void *ctx, Q9IOMAN_u16 path, Q9IOMAN_Operation op,
    Q9IOMAN_u32 count, Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2, Q9IOMAN_Result *result)
{
    struct console_device *console=ctx;
    struct state *s=console->owner; int n;
    (void)arg2;
    if (op == Q9IOMAN_OP_READ || op == Q9IOMAN_OP_READ_LINE)
        n = s->deps.console.read(console->manager_state, path, s->buffer, count, op == Q9IOMAN_OP_READ_LINE);
    else if (op == Q9IOMAN_OP_WRITE || op == Q9IOMAN_OP_WRITE_LINE)
        n = s->deps.console.write(console->manager_state, path, s->buffer, count, op == Q9IOMAN_OP_WRITE_LINE);
    else if (op==Q9IOMAN_OP_GET_STATUS && (count==Q9A_SS_WSIZE || count==Q9A_SS_READY)) {
        n=console->chars.control?console->chars.control(console->chars.state,count):-208;
        if(n>=0) {result->value=(uint32_t)n;n=0;}
    }
    else if (op == Q9IOMAN_OP_GET_STATUS)
        n = s->deps.console.getstat(console->manager_state, path, count, s->buffer, arg1);
    else if (op == Q9IOMAN_OP_SET_STATUS)
        n = s->deps.console.setstat(console->manager_state, path, count, s->buffer, arg1);
    else return Q9IOMAN_E_UNSUPPORTED_OPERATION;
    if (n >= 0) result->transferred = (uint32_t)n;
    return status(s, n);
}
static struct console_device *console_for_backend(struct state *s,const Q9IOMAN_BackendOps *backend)
{
    for(unsigned int i=0;i<CONSOLES;i++)
        if(s->consoles[i].attached && &s->consoles[i].backend==backend) return &s->consoles[i];
    return 0;
}
