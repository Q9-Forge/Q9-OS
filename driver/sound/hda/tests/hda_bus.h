/* The polling test uses RAM for controller registers and never probes PCI. */
struct hda_bus { uintptr_t base; };
static unsigned controllers(struct hda_bus *b, unsigned n) { (void)b; (void)n; return 0; }
static uintptr_t bus_address(const volatile void *p) { return (uintptr_t)p; }
static void enable_controller(struct hda_bus *b) { (void)b; }
static void release_controller(struct hda_bus *b, int ok) { (void)b; (void)ok; }
