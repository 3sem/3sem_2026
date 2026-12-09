#!/bin/bash
# set -euo pipefail  <-- ОТКЛЮЧЕНО, чтобы видеть ошибки

POINTS="${POINTS:-100000000}"
REPS="${REPS:-5}"
THREADS="${THREADS:-1 2 4 8 16 32 64}"

echo "Benchmark: points=$POINTS, reps=$REPS"
echo "Threads to test: [$THREADS]" # Проверяем, что переменная не пустая
printf "%-8s %-12s %-12s %-16s %-16s\n" \
  "Threads" "Time_avg" "Time_std" "Integral_avg" "Integral_std"
echo "--------------------------------------------------------------------------------"

for t in $THREADS; do
  echo -n "Running $t threads... " # Показываем прогресс
  times=()
  integrals=()

  for r in $(seq 1 "$REPS"); do
    outA=$(./progA "$POINTS" "$t")
    # Если progA упал, выводим ошибку и останавливаемся
    if [ $? -ne 0 ]; then
        echo -e "\nОШИБКА progA: $outA"
        exit 1
    fi

    time=$(printf '%s\n' "$outA" | sed -n 's/.*Time: \([0-9.]*\) s.*/\1/p')

    outB=$(./progB)
    if [ $? -ne 0 ]; then
        echo -e "\nОШИБКА progB: $outB"
        exit 1
    fi

    integral=$(printf '%s\n' "$outB" | sed -n 's/.*Calculated Integral: \([0-9.]*\).*/\1/p')

    if [[ -z "$time" || -z "$integral" ]]; then
      echo -e "\nParse error: threads=$t rep=$r" >&2
      echo "A: $outA" >&2
      echo "B: $outB" >&2
      exit 1
    fi

    times+=("$time")
    integrals+=("$integral")
  done
  echo "Done."

  read -r time_avg time_std < <(
    printf '%s\n' "${times[@]}" | awk '
      {s+=$1; ss+=$1*$1; n++}
      END {m=s/n; sd=sqrt((ss/n)-m*m); printf "%.6f %.6f", m, sd}
    '
  )

  read -r int_avg int_std < <(
    printf '%s\n' "${integrals[@]}" | awk '
      {s+=$1; ss+=$1*$1; n++}
      END {m=s/n; sd=sqrt((ss/n)-m*m); printf "%.9f %.9f", m, sd}
    '
  )

  printf "%-8s %-12s %-12s %-16s %-16s\n" \
    "$t" "$time_avg" "$time_std" "$int_avg" "$int_std"
done