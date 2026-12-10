"""Uploads data/packed to a Hugging Face dataset repo. Resumable: run it again after an interruption.

    pip install huggingface_hub
    hf auth login
    python scripts/upload_tables.py <user>/<dataset>
"""

import sys
from pathlib import Path

from huggingface_hub import HfApi

if len(sys.argv) != 2:
    sys.exit(__doc__)

folder = Path(__file__).resolve().parent.parent / "data" / "packed"
HfApi().upload_folder(
    repo_id=sys.argv[1],
    repo_type="dataset",
    folder_path=folder,
    allow_patterns=["*.mtb"],
    commit_message="tables",
)
