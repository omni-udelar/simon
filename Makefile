FEATURES_H = src/oos_features.h

all: $(FEATURES_H) checkmakefiles
	cd src && $(MAKE)

# Header with the #defines of the enabled project features (.oppfeatures).
# It is ignored by git, so a new clone does not have it, and nothing compiles without it:
# QoTEvaluator.h, common.h and all the headers in gnpy/ include it.
#
# It is written to a temporary file and moved: "> $@" would truncate the file BEFORE
# running the command, and a failing opp_featuretool would leave an empty header that
# compiles fine and silently disables GNPY_INTEGRATION: the simulation would run without
# evaluating QoT or writing a dataset, without a single message.
$(FEATURES_H): .oppfeatures
	@command -v opp_featuretool >/dev/null || { \
	echo 'ERROR: opp_featuretool is not in the PATH. Are you inside "opp_env shell"?'; \
	exit 1; }
	opp_featuretool defines > $@.tmp && mv $@.tmp $@

clean: checkmakefiles
	cd src && $(MAKE) clean

cleanall: checkmakefiles
	cd src && $(MAKE) MODE=release clean
	cd src && $(MAKE) MODE=debug clean
	rm -f src/Makefile

# Regenerates src/Makefile. It delegates to makemakefiles, the only place that knows the
# real flags (INET, pybind11 and the Python path derived from sysconfig). A bare
# opp_makemake here would leave a Makefile that does not link.
makefiles:
	$(MAKE) -f makemakefiles

checkmakefiles:
	@if [ ! -f src/Makefile ]; then \
	echo; \
	echo '======================================================================='; \
	echo 'src/Makefile does not exist. Please use "make makefiles" to generate it!'; \
	echo '======================================================================='; \
	echo; \
	exit 1; \
	fi
