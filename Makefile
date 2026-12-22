# Entry point for the repository: make help lists the targets.
# Author: Nicolás Villegas Castillo - Universidad de los Andes
# usage: make help
.DEFAULT_GOAL := help

include firmware/module.mk

##@ Help
help: ## List the targets
	@awk 'BEGIN {FS = ":.*## "} /^##@ / {printf "\n%s\n", substr($$0, 5)} /^[a-z0-9_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)

.PHONY: help
