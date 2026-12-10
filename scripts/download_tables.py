"""Downloads the packed tables (about 9.35 GB) into data/packed.

    pip install huggingface_hub
    python scripts/download_tables.py

Already downloaded files are skipped, so it can be run again after an interruption.
"""

from pathlib import Path

try:
    from huggingface_hub import snapshot_download
except ImportError:
    raise SystemExit("needs huggingface_hub: pip install huggingface_hub")

REPO = "egwy7/nine-mens-morris-tables"
target = Path(__file__).resolve().parent.parent / "data" / "packed"

snapshot_download(repo_id=REPO, repo_type="dataset", local_dir=target, allow_patterns=["*.mtb"])
count = len(list(target.glob("*.mtb")))
print(f"{count} tables in {target}")
if count != 546:
    raise SystemExit("expected 546 tables, run the script again to finish the download")
