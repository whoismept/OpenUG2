drag-runout-test:
	python3 tools/drag_runout_host_test.py src/main.c "$(CC)"
.PHONY: drag-runout-test
