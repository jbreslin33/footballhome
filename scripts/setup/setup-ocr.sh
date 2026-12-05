#!/bin/bash
# scripts/setup/setup-ocr.sh — fh-ocr container image (Tesseract) for 📰 Lighthouse in the Papers:
# check_text.py reads the newsprint around each "Lighthouse" hit to keep the club's finds (mig 5413).
set -e
source "$(dirname "$0")/_lib.sh"
REPO_ROOT="$(setup_repo_root)"
if run_podman image exists localhost/fh-ocr:latest; then
  print_success "fh-ocr image already built"
else
  print_status "Building fh-ocr (Tesseract) container image..."
  if run_podman build -t fh-ocr:latest "$REPO_ROOT/.docker/ocr"; then
    print_success "fh-ocr image built"
  else
    print_warning "fh-ocr build failed — newspaper finds won't be text-checked until: ./setup.sh --only ocr"
  fi
fi
