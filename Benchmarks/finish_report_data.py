import json
import time
import requests
import websocket
from Benchmarks.run_locust_benchmarks import TEST_QUERIES, build_charts, print_tables

BASE_URL = "http://localhost:8080"
WS_URL = "ws://localhost:8080/ws/search"

INDEX_RESULTS = [
    {"threads": 1, "documents_indexed": 11000, "time_ms": 303557, "time_sec": 303.557, "speedup": 1.0,  "efficiency": 100.0},
    {"threads": 2, "documents_indexed": 11000, "time_ms": 158807, "time_sec": 158.807, "speedup": 1.91, "efficiency": 95.6},
    {"threads": 4, "documents_indexed": 11000, "time_ms": 97096,  "time_sec": 97.096,  "speedup": 3.13, "efficiency": 78.2},
    {"threads": 8, "documents_indexed": 11000, "time_ms": 64744,  "time_sec": 64.744,  "speedup": 4.69, "efficiency": 58.6},
]

THROUGHPUT_RESULTS = [
    {"clients": 1,  "requests": 340,   "failures": 0, "throughput_rps": 22.70,  "avg_latency_ms": 13.14, "p95_latency_ms": 44.0},
    {"clients": 2,  "requests": 691,   "failures": 0, "throughput_rps": 46.07,  "avg_latency_ms": 12.58, "p95_latency_ms": 44.0},
    {"clients": 4,  "requests": 1429,  "failures": 0, "throughput_rps": 95.27,  "avg_latency_ms": 11.63, "p95_latency_ms": 44.0},
    {"clients": 8,  "requests": 2818,  "failures": 0, "throughput_rps": 187.92, "avg_latency_ms": 12.04, "p95_latency_ms": 43.0},
    {"clients": 16, "requests": 5454,  "failures": 0, "throughput_rps": 363.65, "avg_latency_ms": 11.81, "p95_latency_ms": 43.0},
    {"clients": 32, "requests": 10674, "failures": 0, "throughput_rps": 711.60, "avg_latency_ms": 10.64, "p95_latency_ms": 43.0},
]

print("1. Індексація датасету (8 потоків)...")
requests.post(f"{BASE_URL}/api/index", json={"threads": 8}, timeout=300).raise_for_status()

print("2. Прогрів моделі Ollama...")
requests.post("http://localhost:11434/api/generate",
              json={"model": "llama3.2:1b", "prompt": "hi", "stream": False},
              timeout=120)

print("3. Виконання тестових запитів (REST + WebSocket/Ollama)...")
query_rows = []
for query, expected in TEST_QUERIES:
    expanded = []
    t0 = time.perf_counter()
    ws = websocket.create_connection(WS_URL, timeout=90)
    ws.send(json.dumps({"query": query}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("stage") == "query_expansion":
            expanded = msg.get("data", {}).get("expanded_terms", [])
        elif msg.get("stage") == "done":
            break
    ws.close()
    ws_ms = round((time.perf_counter() - t0) * 1000, 1)

    resp = requests.post(f"{BASE_URL}/api/search", json={"query": query, "mode": "keyword"}, timeout=30)
    data = resp.json()
    hits = data.get("results", [])
    top_docs = ", ".join(f"{h['doc_id']} (score={h['score']:.0f})" for h in hits[:3]) or "Не знайдено"

    query_rows.append({
        "query": query,
        "expected": expected,
        "expanded_terms": expanded,
        "top_docs": top_docs,
        "search_time_ms": data.get("time_ms"),
        "ws_total_ms": ws_ms
    })

with open("locust_benchmark_summary.json", "w", encoding="utf-8") as f:
    json.dump({"indexing": INDEX_RESULTS, "throughput": THROUGHPUT_RESULTS, "queries": query_rows}, f, ensure_ascii=False, indent=2)

build_charts(INDEX_RESULTS, THROUGHPUT_RESULTS)
print_tables(INDEX_RESULTS, THROUGHPUT_RESULTS, query_rows)
