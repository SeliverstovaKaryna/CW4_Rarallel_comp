import json
import time
import statistics
from concurrent.futures import ThreadPoolExecutor, as_completed
import requests
import matplotlib.pyplot as plt

try:
    import websocket
    HAS_WS = True
except ImportError:
    HAS_WS = False

BASE_URL = "http://localhost:8080"
WS_URL = "ws://localhost:8080/ws/search"

THREAD_COUNTS = [1, 2, 4, 8]
CLIENT_COUNTS = [1, 2, 4, 8, 16, 32]

TEST_QUERIES = [
    ("space movie", "Документи про космос, фантастику та фільми"),
    ("good comedy film", "Рецензії та згадки комедійних фільмів"),
    ("horror thriller", "Документи про фільми жахів та трилери"),
    ("action adventure", "Документи про пригодницьке кіно та бойовики"),
    ("drama oscar actor", "Документи про драматичні фільми та акторську гру"),
]


def check_health():
    res = requests.get(f"{BASE_URL}/api/health", timeout=5)
    res.raise_for_status()
    data = res.json()
    print(f"[HEALTH] Сервер доступний | Ollama: {data.get('ollama')}")
    return data


def benchmark_indexing(thread_counts):
    print("\n=== 1. ТЕСТУВАННЯ ПОБУДОВИ ІНДЕКСУ (ЧАС VS ПОТОКИ) ===")
    results = []

    for threads in thread_counts:
        print(f" -> Запуск індексації на {threads} поток(ах)...", end=" ", flush=True)
        resp = requests.post(
            f"{BASE_URL}/api/index",
            json={"threads": threads},
            timeout=600
        )
        resp.raise_for_status()
        data = resp.json()

        time_ms = data["time_ms"]
        docs = data["documents_indexed"]
        print(f"Готово: {time_ms} мс ({docs} док.)")

        results.append({
            "threads": threads,
            "time_ms": time_ms,
            "time_sec": time_ms / 1000.0,
            "documents_indexed": docs
        })

    # Розрахунок прискорення S_p = T_1 / T_p та ефективності E_p = S_p / p
    t1 = results[0]["time_ms"]
    for r in results:
        p = r["threads"]
        speedup = t1 / r["time_ms"] if r["time_ms"] > 0 else 0
        r["speedup"] = round(speedup, 2)
        r["efficiency"] = round((speedup / p) * 100, 1)

    return results


def single_search_request(query):
    t0 = time.perf_counter()
    resp = requests.post(
        f"{BASE_URL}/api/search",
        json={"query": query, "mode": "keyword"},
        timeout=30
    )
    resp.raise_for_status()
    elapsed_ms = (time.perf_counter() - t0) * 1000.0
    return elapsed_ms, len(resp.json().get("results", []))


def benchmark_throughput(client_counts):
    print("\n=== 2. ТЕСТУВАННЯ THROUGHPUT (ЗАПИТІВ/СЕК VS КІЛЬКІСТЬ КЛІЄНТІВ) ===")
    results = []
    queries_pool = [q[0] for q in TEST_QUERIES]

    for clients in client_counts:
        total_requests = max(40, clients * 10)
        latencies = []

        t_start = time.perf_counter()
        with ThreadPoolExecutor(max_workers=clients) as executor:
            futures = [
                executor.submit(single_search_request, queries_pool[i % len(queries_pool)])
                for i in range(total_requests)
            ]
            for fut in as_completed(futures):
                lat_ms, _ = fut.result()
                latencies.append(lat_ms)

        total_sec = time.perf_counter() - t_start
        rps = total_requests / total_sec
        avg_lat = statistics.mean(latencies)
        p95_lat = sorted(latencies)[int(len(latencies) * 0.95) - 1]

        print(f" -> Клієнтів: {clients:2d} | Запитів: {total_requests:3d} | "
              f"Throughput: {rps:7.2f} req/s | Avg Latency: {avg_lat:6.2f} мс")

        results.append({
            "clients": clients,
            "total_requests": total_requests,
            "total_sec": round(total_sec, 3),
            "throughput_rps": round(rps, 2),
            "avg_latency_ms": round(avg_lat, 2),
            "p95_latency_ms": round(p95_lat, 2)
        })

    return results


def run_functional_queries():
    print("\n=== 3. ФУНКЦІОНАЛЬНЕ ТЕСТУВАННЯ ЗАПИТІВ (REST + WEBSOCKET/OLLAMA) ===")
    rows = []

    for query, expected in TEST_QUERIES:
        expanded_terms = []
        ws_time_ms = None

        if HAS_WS:
            try:
                t0 = time.perf_counter()
                ws = websocket.create_connection(WS_URL, timeout=30)
                ws.send(json.dumps({"query": query}))
                while True:
                    msg = json.loads(ws.recv())
                    if msg.get("stage") == "query_expansion":
                        expanded_terms = msg.get("data", {}).get("expanded_terms", [])
                    elif msg.get("stage") == "done":
                        break
                ws.close()
                ws_time_ms = round((time.perf_counter() - t0) * 1000.0, 1)
            except Exception as e:
                print(f"[WARN] WebSocket помилка для '{query}': {e}")

        resp = requests.post(
            f"{BASE_URL}/api/search",
            json={"query": query, "mode": "keyword"},
            timeout=15
        )
        data = resp.json()
        hits = data.get("results", [])
        top_docs = ", ".join(
            f"{h['doc_id']} (score={h['score']:.0f})" for h in hits[:3]
        ) or "Нічого не знайдено"

        rows.append({
            "query": query,
            "expected": expected,
            "expanded_terms": expanded_terms,
            "hits_count": len(hits),
            "top_docs": top_docs,
            "search_time_ms": data.get("time_ms"),
            "ws_total_ms": ws_time_ms
        })

    return rows


def plot_charts(index_data, throughput_data):
    plt.style.use("seaborn-v0_8-whitegrid")

    threads = [d["threads"] for d in index_data]
    times_sec = [d["time_sec"] for d in index_data]

    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    bars = ax.bar([str(t) for t in threads], times_sec, color="#2563eb", width=0.5)
    ax.plot([str(t) for t in threads], times_sec, color="#1e3a8a", marker="o", linewidth=2)
    ax.set_title("Залежність часу побудови інвертованого індексу від кількості потоків", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість робочих потоків (Thread Pool)", fontsize=11)
    ax.set_ylabel("Час побудови індексу (секунди)", fontsize=11)
    for bar, val in zip(bars, times_sec):
        ax.text(bar.get_x() + bar.get_width() / 2, val + max(times_sec) * 0.02,
                f"{val:.2f} с", ha="center", va="bottom", fontsize=10, fontweight="bold")
    plt.tight_layout()
    plt.savefig("chart1_index_time_vs_threads.png")
    plt.close()

    speedups = [d["speedup"] for d in index_data]

    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    ax.plot(threads, speedups, marker="o", linewidth=2.5, color="#16a34a", label="Реальне прискорення ($S_p = T_1 / T_p$)")
    ax.plot(threads, threads, linestyle="--", linewidth=1.5, color="#94a3b8", label="Ідеальне лінійне прискорення ($S_p = p$)")
    ax.set_title("Прискорення побудови індексу (Закон Амдала)", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість робочих потоків (p)", fontsize=11)
    ax.set_ylabel("Прискорення (разів)", fontsize=11)
    ax.set_xticks(threads)
    for x, y in zip(threads, speedups):
        ax.annotate(f"{y:.2f}x", (x, y), textcoords="offset points", xytext=(0, 8), ha="center", fontsize=10)
    ax.legend()
    plt.tight_layout()
    plt.savefig("chart2_speedup_vs_threads.png")
    plt.close()

    clients = [d["clients"] for d in throughput_data]
    rps = [d["throughput_rps"] for d in throughput_data]

    fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
    ax.plot(clients, rps, marker="s", linewidth=2.5, color="#d97706")
    ax.set_title("Пропускна здатність (Throughput) при паралельних запитах клієнтів", fontsize=12, fontweight="bold")
    ax.set_xlabel("Кількість одночасних клієнтів", fontsize=11)
    ax.set_ylabel("Throughput (запитів / сек)", fontsize=11)
    ax.set_xticks(clients)
    for x, y in zip(clients, rps):
        ax.annotate(f"{y:.1f}", (x, y), textcoords="offset points", xytext=(0, 8), ha="center", fontsize=9)
    plt.tight_layout()
    plt.savefig("chart3_throughput_vs_clients.png")
    plt.close()

    print("\n[OK] Графіки збережено:")
    print("  - chart1_index_time_vs_threads.png")
    print("  - chart2_speedup_vs_threads.png")
    print("  - chart3_throughput_vs_clients.png")


def print_markdown_tables(index_data, throughput_data, query_rows):
    print("\n" + "=" * 70)
    print("ГОТОВІ ТАБЛИЦІ ДЛЯ ПОЯСНЮВАЛЬНОЇ ЗАПИСКИ (MARKDOWN)")
    print("=" * 70)

    print("\n### Таблиця 4.1 — Залежність часу індексації та прискорення від кількості потоків")
    print("| Потоки ($p$) | Документів | Час побудови (мс) | Час побудови (с) | Прискорення ($S_p$) | Ефективність ($E_p$) |")
    print("| :---: | :---: | :---: | :---: | :---: | :---: |")
    for r in index_data:
        print(f"| {r['threads']} | {r['documents_indexed']} | {r['time_ms']} | "
              f"{r['time_sec']:.2f} | {r['speedup']}x | {r['efficiency']}% |")

    print("\n### Таблиця 4.2 — Пропускна здатність системи при одночасних клієнтах")
    print("| Одночасні клієнти | Всього запитів | Загальний час (с) | Throughput (req/s) | Середня затримка (мс) | P95 затримка (мс) |")
    print("| :---: | :---: | :---: | :---: | :---: | :---: |")
    for r in throughput_data:
        print(f"| {r['clients']} | {r['total_requests']} | {r['total_sec']} | "
              f"{r['throughput_rps']} | {r['avg_latency_ms']} | {r['p95_latency_ms']} |")

    print("\n### Таблиця 4.3 — Результати пошуку на тестових запитах")
    print("| Запит | Розширені терміни (Ollama) | Очікуваний результат | Фактичний результат (Топ-3 документи) | Час пошуку (мс) |")
    print("| :--- | :--- | :--- | :--- | :---: |")
    for r in query_rows:
        terms_str = ", ".join(r["expanded_terms"]) if r["expanded_terms"] else "—"
        print(f"| `{r['query']}` | {terms_str} | {r['expected']} | {r['top_docs']} | {r['search_time_ms']} |")


if __name__ == "__main__":
    check_health()
    idx_results = benchmark_indexing(THREAD_COUNTS)
    tp_results = benchmark_throughput(CLIENT_COUNTS)
    q_results = run_functional_queries()

    with open("benchmark_results.json", "w", encoding="utf-8") as f:
        json.dump({
            "indexing": idx_results,
            "throughput": tp_results,
            "queries": q_results
        }, f, ensure_ascii=False, indent=2)

    plot_charts(idx_results, tp_results)
    print_markdown_tables(idx_results, tp_results, q_results)
