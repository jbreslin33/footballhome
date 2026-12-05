# fh-ocr — Tesseract for 📰 Lighthouse in the Papers (scripts/profiles/lighthouse/check_text.py, mig 5413):
# reads the newsprint around each "Lighthouse" hit so the club's finds can be told from real lighthouses.
# Built by scripts/setup/setup-ocr.sh.  Run: sudo podman run --rm -v DIR:/w:Z localhost/fh-ocr tesseract /w/x.png -
FROM docker.io/library/debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends tesseract-ocr tesseract-ocr-eng && rm -rf /var/lib/apt/lists/*
WORKDIR /w
