# Монитор каталога процесса

Сборка:

```bash
cmake -S . -B build && cmake --build build
./build/monitor -d --socket /tmp/linuxcourse-monitor.sock "$$"
```

`$$` — PID текущей оболочки. Для другого процесса подставь его PID. Для запуска не в виде демона используй `-i`. Backup-ы и журнал появятся в каталоге запуска.

```bash
./build/monitor --socket /tmp/linuxcourse-monitor.sock --control STATUS
./build/monitor --socket /tmp/linuxcourse-monitor.sock --control "DIFF 3"
./build/monitor --socket /tmp/linuxcourse-monitor.sock --control STOP
```

`DIFF` выводит последний семпл, `DIFF 3` — до трёх последних. `SET_PERIOD 500` задаёт период в миллисекундах, `SET_PID 12345` меняет наблюдаемый процесс. Передавай команды с аргументом в кавычках.
