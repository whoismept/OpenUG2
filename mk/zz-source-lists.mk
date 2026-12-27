uniq_source_list = $(if $1,$(firstword $1) $(call uniq_source_list,$(filter-out $(firstword $1),$1)))
SRC := $(call uniq_source_list,$(SRC))
GUI_ART_SRC := $(call uniq_source_list,$(GUI_ART_SRC))
PAUSE_TEST_SRC := $(call uniq_source_list,$(PAUSE_TEST_SRC))
