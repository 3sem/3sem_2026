#!/bin/bash

# Собираем проект
make

# Создаем папку для теста
mkdir -p test_run
echo "Hello" > test_run/f1.txt
echo "World" > test_run/f2.txt

# Запускаем сервер в фоне
./server &
SERVER_PID=$!
sleep 1

# Запускаем клиента
./client test_run/f1.txt test_run/f2.txt

# Убиваем сервер
kill $SERVER_PID

# Убираем за собой
rm -rf test_run