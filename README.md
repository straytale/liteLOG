# liteLOG

LiteLog 是一個輕量級的 C 語言結構化日誌程式庫（header-only），讓開發者以自訂 struct 直接記錄二進位 log，取代難以輸出結構資料的 `printf` 除錯。搭配 Python 解析器自動讀取 header 推導欄位定義，將 log 還原為 JSON，方便檢視與分析，適合嵌入式與低成本日誌場景。

## 功能特色

- 結構化記錄：自訂 log 資料型別與 struct，複雜資料直接寫入二進位 log 檔
- 等級分類：支援 INFO / WARNING / ERROR / FATAL 四種等級（可擴充）
- 緩衝批次寫入：累積至上限（預設 1024 筆）自動存檔，或以 `SAVE_NOW` 立即寫入
- 主動沖刷：`flush_log()` 可隨時把緩衝中的 log 寫入檔案，程式結束前呼叫可避免未滿緩衝的 log 遺失
- 自動解析：Python 解析器讀取 `litelog.h` 自動推導 schema（依名稱配對型別與 struct），輸出 JSON
- 輕量易整合：單一 header 檔引入即可使用；header 內的變數與函式皆為 static，多個 .c 檔同時 include 不會發生連結錯誤
- 參數驗證：`add_log()` 檢查等級、型別、動作、NULL 指標與資料大小是否符合該型別的 struct 大小
- 檔案格式 v2（預設）：16-byte 檔頭（magic `LLOG` + 格式版本 + 端序標記）與每筆 CRC-32 校驗；所有多位元組整數以 little-endian 逐 byte 序列化，不依賴 struct padding/對齊。解析器逐筆驗證 CRC，損壞的 record 會被報告（第幾筆）並跳過，不會靜默輸出錯誤資料（見「檔案格式」）
- 向後相容 v1：解析器同時支援舊版 v1 格式（無檔頭、無 CRC），依檔頭 magic 自動判斷版本；寫入端可用 `-DLITELOG_FORMAT_V1` 產生 v1 格式
- 靜態緩衝選項：編譯時加 `-DLITELOG_STATIC_BUFFER` 改用固定大小靜態 byte pool，記錄路徑完全不用 `malloc`/`free`；pool 滿時先 flush 再寫入（見「靜態緩衝」）
- （規劃中）Log rotation：檔案超過上限自動輪替

## 前置需求

- 作業系統：可使用標準 C 檔案 I/O 的平台（範例與測試以 Linux 為準）
- C 編譯器：支援 C11（如 GCC / Clang）
- Python 3（執行解析器與 round-trip 測試時需要）
- 權限需求：無特殊權限；程式需有權限在執行目錄建立 log 檔（預設 `log.bin`）
- 硬體需求：無

## 建置 / 安裝

程式庫本身是 header-only，不需安裝，把 `litelog.h` 複製到專案即可。建置範例程式：

```bash
make
```

或直接編譯：

```bash
gcc -Wall -Wextra -std=c11 -O2 -o example example.c
```

## 使用方式

最小範例：記錄一筆自訂 struct 的 log，並在結束前沖刷緩衝。

```c
#include "litelog.h"

#include <stdio.h>

int main(void)
{
    LOG_DATA_EXAMPLE1 example1 = {
        .cpu_usage = 45,
        .mem_usage = 30,
        .thread_count = 5};

    if (!ADD_LOG(LOG_LEVEL_WARNING, LOG_DATA_TYPE_EXAMPLE1,
                 LOG_ACTION_NONE, &example1, LOG_DATA_TYPE_EXAMPLE1_SIZE))
    {
        fprintf(stderr, "Failed to add log\n");
        return 1;
    }

    /* 程式結束前把緩衝寫入檔案，否則未滿 1024 筆的 log 會遺失 */
    if (!flush_log())
    {
        fprintf(stderr, "Failed to flush logs\n");
        return 1;
    }
    return 0;
}
```

執行範例並解析產生的 log 檔：

```bash
./build/example
python3 parser.py -f log.bin --header litelog.h
```

解析器參數：

| 參數 | 說明 |
|---|---|
| `-f`, `--file` | 要解析的二進位 log 檔（必填，如 `log.bin`） |
| `--header` | 用來推導 schema 的 header 路徑（預設 `litelog.h`） |
| `--format` | 檔案格式：`auto`（預設，依 magic 判斷）、`v1`、`v2` |
| `-o`, `--output` | 輸出 JSON 路徑（預設：log 檔名改 `.json` 副檔名） |

解析器行為：逐筆驗證 v2 record 的 CRC-32；CRC 不符的 record 會在 stderr 報告筆號（`Error: record N: CRC mismatch ...; record skipped`）、自 JSON 輸出中排除，解析繼續處理後續 record，最後以非零結束碼結束並彙總損壞筆號。截斷的 record（檔頭或 payload 不完整）因無法得知下一筆邊界而停止解析，同樣以非零結束碼回報。v1 檔案維持原有解析行為（截斷即報錯停止）。

C API：

| API | 說明 |
|---|---|
| `add_log(level, type, action, data, data_size)` | 加入一筆 log；成功回傳 `true`。`action` 為 `LOG_ACTION_SAVE_NOW` 時加入後立即存檔 |
| `ADD_LOG(...)` | `add_log()` 的巨集別名 |
| `flush_log()` | 立即把緩衝中的 log 寫入檔案；緩衝為空時回傳 `true` |
| `FLUSH_LOG()` | `flush_log()` 的巨集別名 |
| `remove_log()` | 刪除 log 檔（不清除記憶體緩衝，建議在加入任何 log 前呼叫） |
| `litelog_dropped_count()` | 回傳因配置失敗被拒絕的 entry 數（malloc 失敗、entry 大於靜態 pool、或 pool 滿且 flush 失敗）；參數錯誤或緩衝滿存檔失敗的拒絕不計入（可重試） |

回傳值語意：`add_log()` 以 `LOG_ACTION_SAVE_NOW` 觸發存檔、或 `flush_log()` 存檔時，若檔案無法開啟（例如目錄不存在），函式回傳 `false`，但 log 仍保留在緩衝中，修復原因後再呼叫 `flush_log()` 即可寫出，不需重新加入同一筆。若寫入中途失敗（例如磁碟滿），函式回傳 `false` 並捨棄該批緩衝，避免重試時重複寫入。v2 模式下若既有檔案不是相容的 v2 檔（例如舊版 v1 檔、截斷的檔頭、不支援的格式版本），存檔同樣回傳 `false` 並保留緩衝；呼叫 `remove_log()` 後再 `flush_log()` 即可寫入全新的 v2 檔。

自訂 log 型別：新增型別時需同時完成三處，解析器才能自動推導 schema：

1. 定義型別編號：`#define LOG_DATA_TYPE_<NAME> (N)`，並更新 `LOG_DATA_TYPE_MAX`
2. 定義對應 struct：`typedef struct { ... } LOG_DATA_<NAME>;`（`<NAME>` 必須與型別後綴一致，解析器依名稱配對）
3. 定義大小巨集 `LOG_DATA_TYPE_<NAME>_SIZE (sizeof(LOG_DATA_<NAME>))`，並在 `litelog.h` 的 `litelog_expected_data_size()` 加上對應 case

支援的欄位型別：`uint8_t`、`int8_t`、`uint16_t`、`int16_t`、`uint32_t`、`int32_t`、`uint64_t`、`int64_t`、`float`、`double`、`char` 與 `char[N]`。不支援的型別（巢狀 struct、指標、非 char 陣列等）會讓解析器印出警告並把該筆 log 以 raw hex 呈現。

### 格式版本選擇

預設寫入 v2 格式。需要產生舊版 v1 格式（例如餵給只認得 v1 的舊解析器）時，編譯加上 `-DLITELOG_FORMAT_V1`：不寫檔頭、每筆 12-byte record header、無 CRC。現行解析器兩種格式都讀得懂，不需切換。編譯期常數 `LITELOG_FORMAT_VERSION`（2 或 1）可供程式判斷目前寫入的格式。

### 靜態緩衝

預設每筆 log 的 payload 複本以 `malloc` 配置。編譯加上 `-DLITELOG_STATIC_BUFFER` 後改用固定大小的靜態 byte pool，`add_log()` 的配置路徑完全不呼叫 `malloc`/`free`（測試以 `nm` 驗證物件檔無 malloc/free 參照）：

```bash
gcc -Wall -Wextra -std=c11 -O2 -DLITELOG_STATIC_BUFFER -o example example.c
```

容量以 `-DLITELOG_STATIC_POOL_SIZE=<bytes>` 調整（預設 65536）。容量語意：pool 以 bump 方式依序存放各筆 payload 複本，存檔（flush）後整批重置；pool 剩餘空間不足以容納新 entry 時，先把緩衝中的 entries flush 到檔案再寫入新 entry，因此檔案可寫時不會遺失資料；單筆 entry 大於整個 pool 時直接拒絕（回傳 `false`）；pool 滿且 flush 失敗（例如檔案無法開啟）時該筆被拒絕。被拒絕的筆數以 `litelog_dropped_count()` 查詢。`MAX_LOG_ENTRIES`（entry 筆數上限）與 pool 容量是兩個獨立上限，先到者先觸發存檔。注意靜態模式只消除配置器相依，仍使用 stdio 檔案 I/O 與 `time(NULL)`。

### 輸出範例

以下為實測輸出（`example.c` 寫入的 4 筆 v2 log 經解析器轉換的結果；`log_time` 會依執行時間不同）：

```
[
    {
        "log_time": "2026-12-13 12:51:52",
        "log_level": "WARNING",
        "log_type": "EXAMPLE1",
        "cpu_usage": 45,
        "mem_usage": 30,
        "thread_count": 5
    },
    {
        "log_time": "2026-12-13 12:51:52",
        "log_level": "ERROR",
        "log_type": "EXAMPLE2",
        "src_ip": "10.0.0.1",
        "dst_ip": "8.8.8.8",
        "port": 8080
    },
    {
        "log_time": "2026-12-13 12:51:52",
        "log_level": "FATAL",
        "log_type": "EXAMPLE3",
        "name": "TestUser",
        "level": 1
    },
    {
        "log_time": "2026-12-13 12:51:52",
        "log_level": "INFO",
        "log_type": "MSG",
        "msg": "This is a test log message.\n\r"
    }
]
```

## 專案結構

| 檔案 | 說明 |
|---|---|
| `litelog.h` | header-only 程式庫：等級、型別、struct 定義與 `add_log()` / `flush_log()` / `remove_log()`，含 v2 格式序列化、CRC-32 與靜態 pool |
| `example.c` | 範例程式：寫入 4 筆範例 log 並沖刷緩衝 |
| `parser.py` | Python 解析器：讀取 header 推導 schema，將 log 檔（v1/v2）轉成 JSON，v2 逐筆驗證 CRC |
| `tests/test_api.c` | API 測試：參數驗證、fopen 失敗保留緩衝與復原、緩衝滿時重試 |
| `tests/test_multi_tu_main.c`、`tests/test_multi_tu_helper.c` | 多個 .c 檔同時 include header 的連結測試 |
| `tests/check_roundtrip.py` | Round-trip 檢查：比對解析出的 JSON 與預期值 |
| `tests/test_format.c`、`tests/check_v2.py` | v2 格式測試：CRC-32 已知答案向量、檔頭佈局與逐筆 CRC 獨立驗證、JSON 比對 |
| `tests/check_crc_corruption.py` | CRC 損壞偵測測試：竄改 payload 與 record header 各一 byte，驗證解析器報告筆號並以非零結束碼結束 |
| `tests/test_static.c`、`tests/check_static.py` | 靜態 pool 測試：256-byte pool 寫入 43 筆觸發 pool 滿 flush，驗證順序與內容完整（另以 `nm` 驗證無 malloc/free 參照） |
| `tests/test_static_small.c` | 靜態 pool 過大 entry 測試：32-byte pool 拒絕 64-byte MSG 並計數 |
| `tests/test_v1_writer.c`、`tests/check_v1.py` | v1 相容測試：以 `-DLITELOG_FORMAT_V1` 寫出 v1 檔，驗證新解析器可讀且強制 `--format v2` 會失敗 |
| `tests/test_append_guard.c`、`tests/check_append_guard.py` | Append 防護測試：既有檔案非 v2 時存檔拒絕且保留緩衝，`remove_log()` 後復原 |
| `Makefile` | 建置範例與執行測試 |
| `LICENSE` | MIT 授權條款 |

## 運作原理

- C 端先把 log 累積在記憶體緩衝（預設 1024 筆），緩衝滿、`LOG_ACTION_SAVE_NOW` 或呼叫 `flush_log()` 時，以附加模式（`"a+b"`）整批寫入 `log.bin`，寫入後釋放緩衝記憶體並重置索引（清除的是記憶體緩衝，檔案內容是附加而非覆寫）。v2 模式下，首次寫入空檔案時先寫 16-byte 檔頭；附加到既有檔案前先驗證其檔頭（magic、版本、端序標記），不相容就拒絕存檔並保留緩衝，避免把 v2 record 附加到 v1 檔案後面。
- Python 解析器以 regex 讀取 `litelog.h` 的 `#define`（等級與型別編號）與 struct 定義，依名稱把 `LOG_DATA_TYPE_<NAME>` 與 `LOG_DATA_<NAME>` 配對推導 schema，再逐筆解碼二進位 log 輸出 JSON。改 struct 後解析端自動跟上，不需手寫兩份對照表。
- 緩衝上限與檔名可用 `-DMAX_LOG_ENTRIES=...`、`-DLOG_FILE_NAME=...` 覆寫。

### 檔案格式

以下佈局表足以讓第三方實作相容的解析器。所有多位元組整數皆為 **little-endian**，逐 byte 序列化，與主機端序、struct padding 與對齊無關（payload 除外，見下方說明）。

**v2 檔頭（16 bytes，檔案開頭）**

| Offset | 大小 | 欄位 | 值 |
|---|---|---|---|
| 0 | 4 | magic | ASCII `LLOG`（`4C 4C 4F 47`） |
| 4 | 2 | format_version（uint16） | `2` |
| 6 | 2 | header_size（uint16） | `16`；record 自此 offset 開始，解析器應跳至此 offset（允許未來擴充檔頭） |
| 8 | 2 | endian_marker（uint16） | `0x0102`，檔案中 byte 序為 `02 01`；讀到 `01 02` 表示檔案非 little-endian 產生 |
| 10 | 2 | flags（uint16） | `0`（v2 保留，寫入端必為 0，解析器忽略） |
| 12 | 4 | reserved（uint32） | `0`（保留，解析器忽略） |

**v2 record（header_size 之後連續排列）**

| Offset（相對 record 起點） | 大小 | 欄位 | 說明 |
|---|---|---|---|
| 0 | 4 | timestamp（uint32） | Unix 秒數（`time(NULL)` 截斷為 uint32） |
| 4 | 2 | level（uint16） | log 等級編號（`LOG_LEVEL_*`） |
| 6 | 2 | type（uint16） | log 型別編號（`LOG_DATA_TYPE_*`） |
| 8 | 4 | data_size（uint32） | payload 長度（bytes） |
| 12 | 4 | crc32（uint32） | 見下方 CRC 規格 |
| 16 | data_size | payload | 該型別 struct 的原始位元組 |

**CRC 規格**：CRC-32/ISO-HDLC（IEEE 802.3）：反射多項式 `0xEDB88320`、初始值 `0xFFFFFFFF`、最終 XOR `0xFFFFFFFF`（與 zlib `crc32()` 相同；`"123456789"` 的校驗值為 `0xCBF43926`）。覆蓋範圍為該 record 的 header 前 12 bytes（timestamp、level、type、data_size 的序列化 byte）接上全部 payload bytes；CRC 欄位本身不參與計算。

**payload 佈局**：payload 是寫入端 struct 的原始記憶體影像，長度即 `data_size`。解析器以「packed little-endian」假設解碼：欄位依 struct 宣告順序連續排列、無 padding、多位元組欄位 little-endian，`char[N]` 為 N bytes 定長字串（以第一個 NUL 截斷顯示）。因此寫入端 struct 必須滿足 `sizeof(struct)` 等於 packed 大小（欄位順序避免 padding），且多位元組欄位以 little-endian 存放；不滿足時解析器會印出大小不符警告並把該筆以 raw hex 呈現。schema（型別編號、等級編號、各型別欄位）定義在 `litelog.h`，第三方解析器需以同一份 header（或其 schema 摘要）為準。

**v1 格式（舊版，相容讀取）**：無檔頭，record 連續排列，每筆為 12-byte header（timestamp uint32、level uint16、type uint16、data_size uint32，皆 little-endian）接 `data_size` bytes payload，無 CRC。版本判斷：檔案前 4 bytes 為 `LLOG` 視為 v2（並驗證版本與端序標記，不符即報錯），否則視為 v1。理論上 v1 檔案第一筆 timestamp 的 byte 序恰為 `LLOG`（timestamp 值 `0x474F4C4C`）會被誤判為 v2，此時可用 `--format v1` 強制指定。

## 安全與限制

- 非執行緒安全：全域緩衝無鎖保護，多執行緒同時記錄需由呼叫端自行序列化。
- Header 的狀態為 static（每個編譯單位一份）：多個 .c 檔 include 不會連結錯誤，但每個 .c 檔有自己的緩衝；建議只在單一 .c 檔（或單一模組）呼叫記錄 API，`flush_log()` 才沖刷得到同一份緩衝。
- 依賴標準函式庫：使用 stdio 檔案 I/O 與 `time(NULL)`；預設每筆 log 以 `malloc` 配置記憶體，靜態緩衝模式（`-DLITELOG_STATIC_BUFFER`）可消除配置器相依，但仍需要檔案 I/O，不適合無檔案系統的 bare-metal 環境（可插拔儲存後端為規劃中）。
- 平台假設：檔頭與 record header 的整數皆以 little-endian 明確序列化，任何端序的主機寫出的 header 佈局一致；但 payload 仍是 struct 原始位元組，多位元組欄位在 payload 內的 byte 序與 padding 取決於寫入端主機與編譯器。大端序主機寫出的 log，header 與 CRC 仍可正確驗證，但 payload 欄位值會被 little-endian 假設誤讀（見「檔案格式」payload 佈局）。大端序主機未經實測驗證。
- 損毀處理：CRC 可偵測 record 內容損壞，解析器報告損壞筆號、跳過該筆並以非零結束碼結束；但若損壞的是 `data_size` 欄位本身，跳過長度可能錯誤、後續 record 無法保證重新同步（此時通常會連續報告多筆損壞或截斷）。CRC 只能偵測損壞、不能修正。
- Schema 漂移：檔案格式不內嵌 schema 版本；若 `litelog.h` 的 struct 定義在寫入後被修改（欄位增減、順序調整），舊 log 以新 header 解析可能大小不符（以 raw hex 呈現並警告）或欄位錯位。解析舊 log 時請使用寫入當時的 header。
- 時間戳為 uint32_t 秒數（截斷 `time_t`），有 2038 年溢位問題。
- Log 檔以附加模式成長、無輪替機制，長期執行需自行管理檔案大小（rotation 為規劃中）。
- 解析器將整個 log 檔讀入記憶體後解析，極大的 log 檔會佔用對應記憶體。
- `remove_log()` 只刪除檔案，不清除記憶體緩衝；緩衝中若還有 log，下次存檔會重新建立檔案。

## 測試

```bash
make test
```

測試內容：

- Round-trip：建置並執行 `example.c` 產生 v2 `log.bin`，以 `parser.py` 解析後由 `tests/check_roundtrip.py` 比對 JSON 欄位與預期值（等級、型別與各 struct 欄位）。
- API 測試（`tests/test_api.c`）：NULL / 零大小 / 錯誤大小 / 非法等級、型別、動作的參數驗證；以不存在的目錄觸發 fopen 失敗，驗證緩衝保留、緩衝滿時仍可重試，目錄建立後可復原寫入。
- 多檔 include 測試：兩個 .c 檔同時 include `litelog.h` 並連結，驗證無 multiple-definition 連結錯誤。
- v2 格式測試（`tests/test_format.c` + `tests/check_v2.py`）：CRC-32 已知答案向量（`"123456789"` → `0xCBF43926`、分段計算一致性）；寫入 6 筆不同型別/等級（含 `SAVE_NOW` 的二次存檔附加路徑）；Python 端獨立驗證檔頭佈局（magic、版本、header_size、端序標記）、逐筆重算 CRC 與 JSON 內容。
- CRC 損壞偵測（`tests/check_crc_corruption.py`）：竄改第 2 筆 payload 一 byte 與第 1 筆 header 一 byte，驗證解析器以非零結束碼結束、stderr 報告正確筆號、JSON 排除損壞筆且其餘筆完整。
- 靜態 pool 測試（`tests/test_static.c` + `tests/check_static.py`）：以 256-byte pool 寫入 43 筆（觸發 pool 滿 flush），驗證筆數、順序、欄位值與 dropped 計數為 0；另以 `nm` 驗證靜態建置物件檔不參照 `malloc`/`free`。`tests/test_static_small.c` 以 32-byte pool 驗證過大 entry 被拒絕並計數。
- v1 相容測試（`tests/test_v1_writer.c` + `tests/check_v1.py`）：以 `-DLITELOG_FORMAT_V1` 寫出 v1 檔，驗證自動偵測與 `--format v1` 皆正確解析、強制 `--format v2` 以非零結束碼失敗。
- Append 防護測試（`tests/test_append_guard.c` + `tests/check_append_guard.py`）：既有檔案非 v2 時存檔拒絕且緩衝保留，`remove_log()` 後成功寫入全新 v2 檔。

## 授權

MIT License，詳見 [LICENSE](LICENSE)。
