# Паралельна пошукова система з інтеграцією LLM (Ollama)

## 1. Опис проєкту та архітектура

Проєкт реалізує контейнеризовану пошукову систему на **C++20** із багатопотоковою побудовою інвертованого індексу, потокобезпечним доступом до даних, розширенням пошукових запитів (*Query Expansion*) через локальну велику мовну модель **Ollama**, стрімінгом етапів пошуку через **WebSocket**, а також консольним (**CLI**) та веб-інтерфейсом (**Web UI**).

### Ключові компоненти

* **Пул потоків (`ThreadPool`):** власна реалізація керування робочими потоками для паралельного зчитування файлів, токенізації та обробки клієнтських пошукових запитів.
* **Потокобезпечний інвертований індекс (`InvertedIndex`):** хеш-таблиця зі збереженням позицій слів і символів (`charOffset`, `wordOffset`) та синхронізацією доступу без станів гонки (*race condition*).
* **Інтеграція з LLM (`OllamaClient`):** розширення пошукового запиту синонімами та ключовими словами через `POST /api/generate` (`llama3.2:1b`) із синхронізованою чергою запитів (`std::mutex`).
* **Мережевий шар (`SearchServer`):** HTTP REST API та WebSocket сервер на базі **Crow** зі стрімінгом етапів пайплайну (`query_expansion` → `keyword_search` → `done`).
* **Клієнтські застосунки:** консольна утиліта `./search` та односторінковий веб-інтерфейс із візуалізацією етапів пошуку в реальному часі.

---

## 2. Структура репозиторію

```text
.
├── Benchmarks/
│   ├── locustfile.py              # Сценарії навантаження Locust (REST + WebSocket)
│   └── run_locust_benchmarks.py   # Автоматизовані заміри та побудова графіків
├── Data/                          # Директорія з текстовими датасетами (ігнорується Git)
├── Docs/
│   └── uml/                       # UML-діаграми (Use Case, Class, Sequence, Deployment)
├── Scripts/
│   └── prepare_dataset.py         # Завантаження та формування корпусу (1.txt .. N.txt)
├── Src/
│   ├── Cli/                       # Консольний клієнт (./search)
│   └── Server/                    # HTTP/WS сервер, ThreadPool, InvertedIndex, OllamaClient
├── Web/
│   └── index.html                 # Web UI з візуалізацією етапів WebSocket
├── CMakeLists.txt                 # Конфігурація збірки C++20
├── Dockerfile                     # Multi-stage збірка сервера та CLI
├── docker-compose.yml             # Оркестрація search-server та ollama
└── README.md                      # Документація проєкту
```

---

## 3. Підготовка вхідних даних

Для індексації та тестування масштабованості використовується корпус англомовних текстових файлів обсягом **≥ 1 ГБ** (не менше **10 000 документів**). Скрипт автоматично завантажує *IMDB Large Movie Review Dataset* та формує нумеровані файли (`1.txt` .. `11000.txt`):

```bash
python3 Scripts/prepare_dataset.py
```

Після виконання у директорії `Data/medium_1gb` буде створено **11 000** текстових файлів загальним обсягом **~1.15 ГБ**.

---

## 4. Розгортання через Docker Compose

Система запускається однією командою з кореня репозиторію:

```bash
docker compose up --build -d
```

### Сервіси системи

| Сервіс | Контейнер | Порт | Призначення |
| :--- | :--- | :---: | :--- |
| `search-server` | `cw_search_server` | `8080` | Пошуковий сервер (REST API, WebSocket) та Web UI |
| `ollama` | `cw_ollama` | `11434` | Локальний сервіс великої мовної моделі (`llama3.2:1b`) |

Якщо мовна модель `llama3.2:1b` ще не завантажена у том `ollama_data`, виконайте:

```bash
docker exec cw_ollama ollama pull llama3.2:1b
```

Перевірка стану сервісів:

```bash
curl http://localhost:8080/api/health
```

---

## 5. Локальне збирання без Docker (Ubuntu / Linux)

### Крок 1. Встановлення системних залежностей

```bash
sudo apt update && sudo apt install -y build-essential cmake git libasio-dev
```

> **Примітка:** бібліотеки `Crow`, `cpp-httplib` та `nlohmann/json` підключаються автоматично через CMake `FetchContent`.

### Крок 2. Компіляція проєкту

```bash
mkdir -p build && cd build
cmake ..
cmake --build . -j$(nproc)
```

Зібрані виконувані файли розміщуються у `build/Bin/search_server` та `build/Bin/search`.

### Крок 3. Запуск сервера локально

```bash
DATA_DIR=./Data/medium_1gb WEB_DIR=./Web ./build/Bin/search_server
```

---

## 6. Специфікація API

### REST API

| Метод | Ендпоінт | Тіло запиту (JSON) | Приклад відповіді (JSON) |
| :--- | :--- | :--- | :--- |
| `GET` | `/api/health` | — | `{"status": "ok", "ollama": true}` |
| `POST` | `/api/index` | `{"threads": 4}` | `{"status": "ok", "documents_indexed": 11000, "time_ms": 97008}` |
| `POST` | `/api/search` | `{"query": "space movie", "mode": "keyword"}` | `{"results": [{"doc_id": "412.txt", "score": 14.0, "snippet": "..."}], "time_ms": 12}` |
| `GET` | `/api/stats` | — | `{"documents": 11000, "index_build_time_ms": 97008, "threads_used": 4}` |

### WebSocket API (`/ws/search`)

* **Запит клієнта:**

```json
{ "query": "space movie" }
```

* **Послідовність повідомлень сервера:**
  1. **Етап 1 (`query_expansion`):** розширення запиту через Ollama:
     ```json
     {"stage": "query_expansion", "data": {"original": "space movie", "expanded_terms": ["film", "cinema", "sci-fi"]}}
     ```
  2. **Етап 2 (`keyword_search`):** паралельний пошук в інвертованому індексі:
     ```json
     {"stage": "keyword_search", "data": {"results": [{"doc_id": "412.txt", "score": 14.0, "snippet": "..."}], "time_ms": 15}}
     ```
  3. **Етап 3 (`done`):** завершення пайплайну:
     ```json
     {"stage": "done"}
     ```

---

## 7. Використання клієнтів

### Web UI

1. Відкрийте у браузері **`http://localhost:8080/`**.
2. Вкажіть кількість потоків та натисніть **«Перебудувати індекс»**.
3. Введіть пошуковий запит англійською мовою та натисніть **«Пошук (WebSocket)»** для перегляду етапів роботи LLM і результатів.

### CLI-клієнт

```bash
# Перевірка з'єднання із сервером
./build/Bin/search --health

# Побудова індексу на 4 потоках
./build/Bin/search --index 4

# Пошук за запитом
./build/Bin/search "space movie"

# Статистика побудованого індексу
./build/Bin/search --stats
```

---

## 8. Навантажувальне тестування та масштабованість

Для дослідження залежності часу індексації від кількості потоків та пропускної здатності (*Throughput*) використовується фреймворк **Locust**:

```bash
pip install locust matplotlib requests websocket-client
python3 Benchmarks/run_locust_benchmarks.py
```

### Артефакти тестування

* `locust_reports/` — CSV-звіти запитів та затримок від Locust.
* `chart1_index_time_vs_threads.png` — графік часу побудови індексу залежно від кількості потоків.
* `chart2_speedup_vs_threads.png` — графік прискорення ($S_p = T_1 / T_p$) порівняно з лінійним.
* `chart3_throughput_vs_clients.png` — графік пропускної здатності (`req/s`) залежно від кількості одночасних клієнтів.