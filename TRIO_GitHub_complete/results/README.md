# Результаты

600s_chain_summary.txt — перенос из report.docx, не оригинальный лог. 60s_chain_summary.txt — перенос из report (1).docx.

Файлы образца ISIS-CHN1 `*_chain_samples.csv`, `*_node1.log`, `*_node1.rc`, `*_timing_hist_all.csv/svg`, `*_timing_hist_node01.csv/svg` не приложены для этой версии TRIO. Не подменяются чужими данными. Для получения гистограмм запустите check_results.py на настоящем trio_all_cycles.csv. Графики figures/ показывают только агрегаты. Материалы GDB/CTest/fuzz отсутствуют, см. LAB3.md.

## Результат 60 с
```text
cycles=8677286 warmup_not_counted=1000
lost=4
bad=0
over_200us=164
avg_ns=5418
p999_ns=28435
max_ns=1606825
RESULT=FAIL
```
