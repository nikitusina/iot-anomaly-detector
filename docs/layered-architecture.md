# Схема слоёв

Вариант 2 — детектор аномалий в потоке показаний IoT-датчиков.
Номера проблем №1–№3 объединяют риски R1–R6 из ПР-1; R7 и R8 рассмотрены в пояснительной записке.

```mermaid
flowchart LR
    Client[Клиент: источник измерений]
    subgraph Entry[Слой входа]
        Controller[REST Controller: JSON, проверка полей, 400 и 500]
    end
    subgraph Business[Слой бизнес-логики]
        UC[ProcessMeasurement Use Case: анализ до обновления окна]
        Worker[DeliverAlert Use Case: доставка и повтор]
    end
    subgraph Ports[Слой портов]
        MP[IModelPort]
        SP[IStatePort]
        LP[ILoggerPort]
        MetP[IMetricsPort]
        NP[INotificationPort]
        CP[IConfigPort]
    end
    subgraph Adapters[Слой адаптеров]
        MA[Model Adapter: расчёт и граничные случаи]
        SA[State Adapter: окно на датчик, журнал и очередь]
        LA[Logger Adapter: структурированные ошибки]
        ME[Metrics Adapter: задержка и ошибки]
        NA[Notification Adapter: подтверждение и повтор]
        CA[Config Adapter: проверка настроек]
    end
    subgraph Data[Слой данных и внешние системы]
        State[(State Storage)]
        Logs[(Log Storage)]
        Mon[Внешний мониторинг]
        Engineer[Получатель тревог]
        Config[Конфигурационный файл]
    end
    Client -->|HTTPS / JSON| Controller
    Controller -->|Валидное измерение| UC
    Controller --> LP
    Controller --> MetP
    UC --> CP
    UC --> SP
    UC --> MP
    UC --> LP
    UC --> MetP
    Worker --> SP
    Worker --> NP
    Worker --> LP
    Worker --> MetP
    MP --> MA
    SP --> SA
    LP --> LA
    MetP --> ME
    NP --> NA
    CP --> CA
    SA --> State
    LA --> Logs
    ME --> Mon
    NA --> Engineer
    CA --> Config
    P1["№1: рост истории, копирование, общая история, задержка (R1/R4/R5)"]
    P2["№2: пустая история, нулевая дисперсия, ошибки ввода (R2/R3)"]
    P3["№3: отсутствует диагностика, ошибки записи тревог, жёсткие настройки (R6)"]
    P1 -. устраняется .-> SA
    P1 -. устраняется .-> UC
    P1 -. устраняется .-> MA
    P2 -. устраняется .-> Controller
    P2 -. устраняется .-> MA
    P3 -. устраняется .-> LA
    P3 -. устраняется .-> ME
    P3 -. устраняется .-> NA
    P3 -. устраняется .-> CA
```

Сплошные стрелки — вызовы через интерфейсы и взаимодействия; пунктирные — связь недостатков с решениями. Бизнес-логика не зависит от конкретного хранилища, формата логов и транспорта модели. Адаптер состояния хранит ограниченные окна, результаты и очередь тревог; подтверждение приёма возвращается только после устойчивой записи. Модель в данном варианте — статистический алгоритм, а не обученная нейросеть.
