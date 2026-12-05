#!/bin/bash

# Собираем проект
make

if [ $? -ne 0 ]; then
    echo "Build failed!"
    exit 1
fi

# Удаляем старые логи
rm -f server.log client.log

# Запускаем сервер в фоне
./server &
SERVER_PID=$!

# Ждем, пока сервер запустится
sleep 1

# Запускаем клиента (можно передать параметры, например -p 1000 для скорости)
# Если клиент должен найти сервер сам через broadcast, просто запускаем без аргументов.
# Если хочешь указать IP явно (чтобы не зависеть от broadcast), используй -i 127.0.0.1
echo "Запуск клиента..."
CLIENT_OUT=$(./client -n 10 -p 100000)
echo "$CLIENT_OUT"

# Убиваем сервер
kill $SERVER_PID 2>/dev/null

# Проверяем, что результат появился либо в выводе клиента, либо в client.log
if echo "$CLIENT_OUT" | grep -q "Final Result" || grep -q "Final Result" client.log; then
    echo "=== ТЕСТ ПРОЙДЕН: Результат получен ==="
else
    echo "=== ТЕСТ НЕ ПРОЙДЕН: Результат не найден ==="
    echo "Смотри client.log и server.log"
fi