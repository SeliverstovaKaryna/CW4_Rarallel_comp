import json
import random
from locust import HttpUser, User, task, between
import websocket

QUERIES = [
    "space movie",
    "good comedy film",
    "horror thriller",
    "action adventure",
    "drama oscar actor",
    "science fiction future",
    "romantic love story",
    "war history documentary"
]


class KeywordSearchUser(HttpUser):
    wait_time = between(0.01, 0.05)

    @task
    def search_keyword(self):
        query = random.choice(QUERIES)
        with self.client.post(
            "/api/search",
            json={"query": query, "mode": "keyword"},
            name="POST /api/search",
            catch_response=True
        ) as response:
            if response.status_code != 200:
                response.failure(f"HTTP {response.status_code}")
            else:
                data = response.json()
                if "results" not in data:
                    response.failure("Missing 'results' in JSON")


class WebSocketOllamaUser(User):
    wait_time = between(0.1, 0.3)

    @task
    def ws_search_pipeline(self):
        query = random.choice(QUERIES)
        ws_url = self.host.replace("http://", "ws://").replace("https://", "wss://") + "/ws/search"
        import time
        start_time = time.perf_counter()
        try:
            ws = websocket.create_connection(ws_url, timeout=30)
            ws.send(json.dumps({"query": query}))
            while True:
                raw = ws.recv()
                msg = json.loads(raw)
                if msg.get("stage") == "done":
                    break
            ws.close()
            total_ms = (time.perf_counter() - start_time) * 1000
            self.environment.events.request.fire(
                request_type="WS",
                name="/ws/search (Ollama + Index)",
                response_time=total_ms,
                response_length=len(raw),
                exception=None,
            )
        except Exception as e:
            total_ms = (time.perf_counter() - start_time) * 1000
            self.environment.events.request.fire(
                request_type="WS",
                name="/ws/search (Ollama + Index)",
                response_time=total_ms,
                response_length=0,
                exception=e,
            )
