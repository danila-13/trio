# Запуск

Скопировать проект на локальный диск Ubuntu. Нужны g++, make, iproute2, sudo и /dev/cpu_dma_latency для RT.

```bash
cd trio_raw
make
sudo sysctl -w kernel.sched_rt_runtime_us=-1
sudo bash run_vm.sh 60 benchmark 2 4 6
sudo bash run_vm.sh 600 benchmark 2 4 6
```

Скрипт создаёт временные namespace и bridge, удаляет их после завершения. tune.sh предназначен для настройки интерфейса и меняет системные параметры; не требуется автоматически.

Результаты создаются в trio_raw/results/. Для каждого прогона сохраните CSV, журналы, exit_codes.txt и environment.txt.
