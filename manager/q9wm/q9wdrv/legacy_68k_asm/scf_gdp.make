#############################################################################
# SCF gdp driver (Q9 Framebuffer-Grundfunktionen, Schritt 5.29)
#############################################################################

# disable object file rules as we call the linker directly
-bo

SDIR		= .				# driver is local to this port
ODIR		= ../CMDS/BOOTOBJS
RDIR		= ./RELS
MAKER		= ./scf_gdp.make		# this file
FLAGFILE	= $(ODIR)/.updated
SYSDEFS		= ../systype.d
RFLAGS		= -qb -u=. -u=$(OSDEFS) -u=$(MACDIR)
SLIB		= $(SYSRELS)/sys.l \
		  $(SYSRELS)/scfstat.l
LFLAGS		= -l=$(SLIB) -gu=0.0

DRVR		= gdp

build: $(ODIR) $(RDIR) $(DRVR)

$(DRVR): $(SLIB) $(RDIR)/$(DRVR).r
	$(LC) $(LFLAGS) $(RDIR)/$(DRVR).r -O=$(ODIR)/$*
	$(TOUCH) $(FLAGFILE)

$(RDIR)/$(DRVR).r: $(SDIR)/$(DRVR).a $(SYSDEFS) $(MAKER)
	$(RC) $(RFLAGS) $(SDIR)/$(DRVR).a -O=$@

$(ODIR) $(RDIR):
	@$(MD) $@

clean:
	$(RM) $(RDIR)/$(DRVR).r $(ODIR)/$(DRVR)
