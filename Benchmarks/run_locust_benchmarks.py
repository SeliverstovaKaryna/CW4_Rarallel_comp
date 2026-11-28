import csv
import json
import os
import subprocess
import time
import requests
import websocket
import matplotlib.pyplot as plt

BASE_URL = "http://localhost:8080"
WS_URL = "ws://localhost:8080/ws/search"

THREAD_COUNTS = [1, 2, 4, 8]
CLIENT_COUNTS = [1, 2, 4, 8, 16, 32]
LOCUST_RUN_SECONDS = "15s"

TEST_QUERIES = [
    ("space movie", "Документи про космос, фантастику та фільми"),
    ("good comedy film", "Рецензії та згадки комедійних фільмів"),
    ("horror thriller", "Документи про фільми жахів та трилери"),
    ("action adventure", "Документи про пригодницьке кіно та бойовики"),
    ("drama oscar actor", "Документи про драматичні фільми та акторську гру"),
]


def check_health():
    r = requests.get(f"{BASE_URL}/api/health", timeout=5)
    r.raise_for_status()
    print(f"[HEALTH] {r.json()}")


def run_indexing_benchmarks():
    print("\n=== 1. ЗАМІРИ ІНДЕКСАЦІЇ (ЧАС VS ПОТОКИ) ===")
    results = []
    for threads in THREAD_COUNTS:
        print(f" -> POST /api/index (threads={threads})...", end=" ", flush=True)
        resp = requests.post(f"{BASE_URL}/api/index", json={"threads": threads}, timeout=600)
        resp.raise_for_status()
        data = resp.json()
        time_ms = data["time_ms"]
        docs = data["documents_indexed"]
        print(f"{time_ms} мс ({docs} документів)")
        results.append({
            "threads": threads,
            "documents_indexed": docs,
            "time_ms": time_ms,
            "time_sec": round(time_ms / 1000.0, 3)
        })

    t1 = results[0]["time_ms"]
    for r in results:
        p = r["threads"]
        s = t1 / r["time_ms"] if r["time_ms"] > 0 else 0
        r["speedup"] = round(s, 2)
        r["efficiency"] = round((s / p) * 100, 1)

    return results


def run_locust_throughput():
    print("\n=== 2. НАВАНТАЖУВАЛЬНЕ ТЕСТУВАННЯ LOCUST (THROUGHPUT VS КЛІЄНТИ) ===")
    os.makedirs("locust_reports", exist_ok=True)
    results = []

    for users in CLIENT_COUNTS:
        csv_prefix = f"locust_reports/run_{users}u"
        spawn_rate = min(users, 10)
        cmd = [
            "locust",
            "-f", "Benchmarks/locustfile.py",
            "KeywordSearchUser",
            "--headless",
            "--host", BASE_URL,
            "-u", str(users),
            "-r", str(spawn_rate),
            "-t", LOCUST_RUN_SECONDS,
            "--csv", csv_prefix,
            "--only-summary"
        ]
        print(f" -> Запуск Locust: {users} одночасних клієнтів на {LOCUST_RUN_SECONDS}...", end=" ", flush=True)
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)

        stats_file = f"{csv_prefix}_stats.csv"
        with open(stats_file, newline="", encoding="utf-8") as f:
            reader = csv.DictReader(f)
            for row in reader:
                if row["Name"] == "Aggregated":
                    rps = float(row["Requests/s"])
                    avg_ms = float(row["Average Response Time"])
                    p95_ms = float(row["95%"])
                    req_count = int(row["Request Count"])
                    fail_count = int(row["Failure Count"])
                    print(f"Throughput: {rps:.2f} req/s | Avg: {avg_ms:.2f} мс | P95: {p95_ms:.2f} мс")
                    results.append({
                        "clients": users,
                        "requests": req_count,
                        "failures": fail_count,
                        "throughput_rps": round(rps, 2),
                        "avg_latency_ms": round(avg_ms, 2),
                        "p95_latency_ms": round(p95_ms, 2)
                    })
                    break
    return results


def run_functional_tests():
    print("\n=== 3. ФУНКЦІОНАЛЬНІ ТЕСТИ (REST + WEBSOCKET/OLLAMA) ===")
    rows = []
    for query, expected in TEST_QUERIES:
        expanded = []
        ws_ms = 0
        try:
            t0 = time.perf_counter()
            ws = websocket.create_connection(WS_URL, timeout=30)
            ws.send(json.dumps({"query": query}))
            while True:
                msg = json.loads(ws.recv())
                if msg.get("stage") == "query_expansion":
                    expanded = msg.get("data", {}).get("expanded_terms", [])
                elif msg.get("stage") == "done":
                    break
            ws.close()
            ws_ms = round((time.perf_counter() - t0) * 1000, 1)
        except Exception as e:
            print(f"[WARN] WS error for '{query}': {e}")

        resp = requests.post(f"{BASE_URL}/api/search", json={"query": query, "mode": "keyword"}, timeout=15)
        data = resp.json()
        hits = data.get("results", [])
        top_docs = ", ".join(f"{h['doc_id']} (score={h['score']:.0f})" for h in hits[:3]) or "Не знайдено"

        rows.append({
            "query": query,
            "expected": expected,
            "expanded_terms": expanded,
            "top_docs": top_docs,
            "search_time_ms": data.get("time_ms"),
            "ws_total_ms": ws_ms
        })
    return rows


def build_charts(idx_data, tp_data):
    plt.style.use("seaborn-v0_8-whitegrid")

    threads = [d["threads"] for d in idx_data]
    times = [d["time_sec"] for d in idx_data]

    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    bars = ax.bar([str(t) for t in threads], times, color="#2563eb", width=0.5)
    ax.plot([str(t) for t in threads], times, color="#1e3a8a", marker="o", linewidth=2)
    ax.set_title("Час побудови інвертованого індексу vs Кількість потоків", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість потоків (Thread Pool)")
    ax.set_ylabel("Час побудови (секунди)")
    for bar, val in zip(bars, times):
        ax.text(bar.get_x() + bar.get_width() / 2, val + max(times) * 0.02,
                f"{val:.2f} с", ha="center", va="bottom", fontweight="bold")
    plt.tight_layout()
    plt.savefig("chart1_index_time_vs_threads.png")
    plt.close()

    speedups = [d["speedup"] for d in idx_data]
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    ax.plot(threads, speedups, marker="o", linewidth=2.5, color="#16a34a", label="Реальне прискорення ($S_p = T_1 / T_p$)")
    ax.plot(threads, threads, linestyle="--", linewidth=1.5, color="#94a3b8", label="Лінійне прискорення ($S_p = p$)")
    ax.set_title("Прискорення побудови індексу (Закон Амдала)", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість потоків (p)")
    ax.set_ylabel("Прискорення (разів)")
    ax.set_xticks(threads)
    for x, y in zip(threads, speedups):
        ax.annotate(f"{y:.2f}x", (x, y), textcoords="offset points", xytext=(0, 8), ha="center")
    ax.legend()
    plt.tight_layout()
    plt.savefig("chart2_speedup_vs_threads.png")
    plt.close()

    clients = [d["clients"] for d in tp_data]
    rps = [d["throughput_rps"] for d in tp_data]
    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    ax.plot(clients, rps, marker="s", linewidth=2.5, color="#d97706")
    ax.set_title("Throughput (запитів/сек) vs Кількість одночасних клієнтів (Locust)", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість одночасних клієнтів (Locust Users)")
    ax.set_ylabel("Throughput (req/s)")
    ax.set_xticks(clients)
    for x, y in zip(clients, rps):
        ax.annotate(f"{y:.1f}", (x, y), textcoords="offset points", xytext=(0, 8), ha="center")
    plt.tight_layout()
    plt.savefig("chart3_throughput_vs_clients.png")
    plt.close()


def print_tables(idx_data, tp_data, q_data):
    print("\n### Таблиця 4.1 — Час побудови індексу та прискорення")
    print("| Потоки ($p$) | Документів | Час (мс) | Час (с) | Прискорення ($S_p$) | Ефективність ($E_p$) |")
    print("| :---: | :---: | :---: | :---: | :---: | :---: |")
    for r in idx_data:
        print(f"| {r['threads']} | {r['documents_indexed']} | {r['time_ms']} | {r['time_sec']} | {r['speedup']}x | {r['efficiency']}% |")

    print("\n### Таблиця 4.2 — Throughput при паралельних клієнтах (Locust)")
    print("| Одночасні клієнти | Всього запитів | Throughput (req/s) | Avg Latency (мс) | P95 Latency (мс) |")
    print("| :---: | :---: | :---: | :---: | :---: |")
    for r in tp_data:
        print(f"| {r['clients']} | {r['requests']} | {r['throughput_rps']} | {r['avg_latency_ms']} | {r['p95_latency_ms']} |")

    print("\n### Таблиця 4.3 — Результати пошуку на тестових запитах")
    print("| Запит | Розширені терміни (Ollama) | Очікуваний результат | Фактичний результат (Топ-3) | Час пошуку (мс) |")
    print("| :--- | :--- | :--- | :--- | :---: |")
    for r in q_data:
        terms = ", ".join(r["expanded_terms"]) if r["expanded_terms"] else "—"
        print(f"| `{r['query']}` | {terms} | {r['expected']} | {r['top_docs']} | {r['search_time_ms']} |")


if __name__ == "__main__":
    check_health()
    idx_res = run_indexing_benchmarks()
    tp_res = run_locust_throughput()
    q_res = run_functional_tests()

    with open("locust_benchmark_summary.json", "w", encoding="utf-8") as f:
        json.dump({"indexing": idx_res, "throughput": tp_res, "queries": q_res}, f, ensure_ascii=False, indent=2)

    build_charts(idx_res, tp_res)
    print_tables(idx_res, tp_res, q_res)
