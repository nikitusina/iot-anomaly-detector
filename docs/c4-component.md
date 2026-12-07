# C4 Component Diagram

```mermaid
C4Component
    title Внутреннее устройство API Service
    System_Ext(client, "Клиент", "Источник измерений")
    Container(model, "Model Adapter", "C++ / HTTP", "Статистическая классификация")
    ContainerDb(state, "State Storage", "Транзакционное хранилище", "Окна, результаты и очередь тревог")
    ContainerDb(logs, "Log Storage", "Хранилище событий", "Диагностические записи")
    System_Ext(monitoring, "Мониторинг", "Сбор метрик")
    Container_Boundary(api, "API Service") {
        Component(controller, "REST Controller", "C++ / REST", "1. Приём JSON и формирование HTTP-ответа")
        Component(validator, "Data Validator", "C++", "2. Проверка полей, формата и конечности числа")
        Component(uc, "ProcessMeasurement Use Case", "C++", "3–6. Настройки, история, классификация, запись результата")
        Component(config, "Config Adapter", "IConfigPort", "Версионированная конфигурация и реестр датчиков")
        Component(history, "State Adapter", "IStatePort", "Транзакции, отдельные окна и устойчивая очередь")
        Component(adapter, "Model Client Adapter", "IModelPort", "Вызов статистической модели")
        Component(alert, "Alert Generator", "C++", "Формирует тревогу с ID и диагностическими полями")
        Component(logger, "Logger Adapter", "ILoggerPort", "Структурированные логи")
        Component(metrics, "Metrics Adapter", "IMetricsPort", "Задержки, счётчики, состояние")
    }
    Rel(client, controller, "1. Передаёт измерение / получает ответ", "HTTPS / JSON")
    Rel(controller, validator, "2. Проверяет структуру и значения", "validate")
    Rel(controller, uc, "3. Передаёт валидное измерение", "execute")
    Rel(uc, config, "3a. Получает порог, W, версию и реестр; проверяет ID", "IConfigPort")
    Rel(uc, history, "4. Читает окно в транзакции с блокировкой по ID", "IStatePort")
    Rel(uc, adapter, "5. Вычисляет результат до добавления значения", "IModelPort")
    Rel(adapter, model, "5a. Передаёт окно, k и измерение", "HTTP / JSON")
    Rel(uc, alert, "6a. При аномалии формирует тревогу", "generate")
    Rel(uc, history, "6b. Обновляет окно, записывает результат и тревогу атомарно", "IStatePort")
    Rel(history, state, "Чтение и запись", "Транзакционный интерфейс БД")
    Rel(controller, logger, "Фиксирует ошибки входа и обработки", "ILoggerPort")
    Rel(uc, logger, "Фиксирует результат тревоги и сбои", "ILoggerPort")
    Rel(logger, logs, "Сохраняет событие", "Интерфейс хранилища")
    Rel(controller, metrics, "Фиксирует задержку запроса и ошибки", "IMetricsPort")
    Rel(uc, metrics, "Фиксирует обработку и факт тревоги", "IMetricsPort")
    Rel(monitoring, controller, "Запрашивает метрики", "HTTP /metrics")
    Rel(controller, metrics, "Возвращает метрики", "IMetricsPort")
```

Порядок обработки:

1. REST Controller принимает JSON и передаёт его валидатору. Неверный запрос получает HTTP 400, история не изменяется.
2. Use Case загружает действующую конфигурацию, проверяет ID датчика и получает его окно в транзакции. Для неизвестного ID возвращается HTTP 400.
3. Через IModelPort вызывается Model Adapter. Неполное окно даёт статус `warming_up`; для полного окна рассчитывается результат по правилу ПР-2, включая нулевую дисперсию.
4. При аномалии создаётся тревога. Результат, обновлённое окно и запись в очереди тревог сохраняются одной транзакцией. Только после успешной записи возвращается HTTP 200. При внутреннем сбое возвращается HTTP 500 без внутренних подробностей.
5. Отдельный Use Case Worker читает устойчивую очередь и отправляет тревоги получателю. При отказе запись сохраняется; повторная доставка использует тот же ID, удаление из активной очереди — после подтверждения. Задержка доставки измеряется до подтверждения получателем, а не до HTTP 200.
6. Диагностические события и метрики доступны мониторингу. При сбое хранилища логов запись ошибки направляется также в стандартный поток ошибок для внешнего сборщика.

Порядок вычислений для одного датчика сериализуется; разные датчики могут обрабатываться параллельно. Политика повторов входных измерений и запоздавших данных остаётся вопросом согласования из ПР-2 (D-10).
