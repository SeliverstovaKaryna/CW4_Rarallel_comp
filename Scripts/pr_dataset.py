import os
import re
import shutil
import tarfile
import urllib.request
from pathlib import Path

DATA_ROOT = Path("Data")
IMDB_URL = "https://ai.stanford.edu/~amaas/data/sentiment/aclImdb_v1.tar.gz"
ARCHIVE_PATH = Path("aclImdb_v1.tar.gz")

TARGETS = [
    ("small_200mb", 2500, 85 * 1024),     # ~212 МБ, 2 500 файлів
    ("medium_1gb", 11000, 105 * 1024),   # ~1.15 ГБ, 11 000 файлів (> 1 ГБ і > 10k док.)
    ("full_2gb", 15000, 145 * 1024),     # ~2.17 ГБ, 15 000 файлів (> 2 ГБ і > 10k док.)
]

def load_imdb_texts():
    if not ARCHIVE_PATH.exists():
        print(f"[INFO] Завантаження IMDB dataset з {IMDB_URL} (~84 МБ)...")
        urllib.request.urlretrieve(IMDB_URL, ARCHIVE_PATH)

    print("[INFO] Розпакування та зчитування текстів у пам'ять...")
    texts = []
    clean_re = re.compile(r"<br\s*/?>", re.IGNORECASE)

    with tarfile.open(ARCHIVE_PATH, "r:gz") as tar:
        for member in tar.getmembers():
            if member.isfile() and member.name.endswith(".txt") and (
                "/pos/" in member.name or "/neg/" in member.name or "/unsup/" in member.name
            ):
                f = tar.extractfile(member)
                if f:
                    raw = f.read().decode("utf-8", errors="ignore")
                    cleaned = clean_re.sub("\n", raw).strip()
                    if cleaned:
                        texts.append(cleaned)

    print(f"[OK] Завантажено {len(texts)} унікальних англомовних документів.")
    return texts


def generate_folder(folder_name, num_files, target_bytes_per_file, corpus):
    out_dir = DATA_ROOT / folder_name
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    total_written = 0
    corpus_idx = 0
    corpus_len = len(corpus)

    for doc_num in range(1, num_files + 1):
        chunks = []
        current_size = 0
        while current_size < target_bytes_per_file:
            text = corpus[corpus_idx % corpus_len]
            corpus_idx += 1
            chunks.append(text)
            current_size += len(text) + 2

        content = "\n\n".join(chunks)
        file_path = out_dir / f"{doc_num}.txt"
        file_path.write_text(content, encoding="utf-8")
        total_written += len(content.encode("utf-8"))

        if doc_num % 2500 == 0 or doc_num == num_files:
            print(f"  [{folder_name}] Створено {doc_num}/{num_files} файлів "
                  f"({total_written / (1024**3):.2f} ГБ)")


if __name__ == "__main__":
    DATA_ROOT.mkdir(exist_ok=True)
    corpus = load_imdb_texts()

    for folder_name, num_files, file_size in TARGETS:
        print(f"\n=== Формування {folder_name} ({num_files} файлів: 1.txt .. {num_files}.txt) ===")
        generate_folder(folder_name, num_files, file_size, corpus)

    print("\n[ГОТОВО] Усі датасети сформовано!")
