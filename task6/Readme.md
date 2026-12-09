# Демон слежения за файлами

Утилита, работающая как демон и отслеживающая правки текстовых файлов в рабочем каталоге выбранного процесса.

## Как собрать

```bash
cd homework
cmake -S . -B build
cmake --build build
```

## Как запускать

### Обычный (интерактивный) режим — используется по умолчанию

```bash
./daemon -p <PID>
```

Тот же режим можно указать флагом `-i`:

```bash
./daemon -p <PID> -i
```

### Фоновый режим (демон)

```bash
./daemon -p <PID> -d
```

## Что можно вводить в интерактивном режиме

| Ввод | Результат |
|---|---|
| `status` | вывести текущее состояние |
| `show_diff` | вывести последний diff |
| `show_k_diffs <k>` | вывести k последних диффов |
| `set_pid <pid>` | переключиться на другой PID |
| `set_period <ms>` | поменять интервал семплирования (мс) |
| `quit` / `exit` | завершить работу |
| Enter | снять снимок вручную |

## Как отдавать команды демону

Для связи демон открывает FIFO `/tmp/daemon_monitor_fifo`. Команды отправляются записью в него:

```bash
echo "status" > /tmp/daemon_monitor_fifo
echo "show_diff" > /tmp/daemon_monitor_fifo
echo "show_k_diffs 5" > /tmp/daemon_monitor_fifo
echo "set_pid <pid>" > /tmp/daemon_monitor_fifo
echo "set_period <ms>" > /tmp/daemon_monitor_fifo
```

## Куда сохраняются бекапы

Каталог `/tmp/daemon_backups/`:

- `full_*` — полные копии файлов;
- `diff_*_sample_<N>` — промежуточные изменения.

## Куда пишутся логи

В файл `debug.log` в текущем каталоге.