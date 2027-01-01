# docs/PROVENANCE.md against the code: IDs, statuses, files and tags
provenance-check:
	python3 tools/provenance_check.py
	python3 tools/provenance_check_test.py
.PHONY: provenance-check
