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
- （規劃中）檔案格式版本化：magic + 版本 + 端序標記與每筆 CRC，損毀時可跳過該筆繼續解析
- （規劃中）固定大小靜態緩衝取代逐筆 malloc，落實嵌入式定位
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
| `-o`, `--output` | 輸出 JSON 路徑（預設：log 檔名改 `.json` 副檔名） |

C API：

| API | 說明 |
|---|---|
| `add_log(level, type, action, data, data_size)` | 加入一筆 log；成功回傳 `true`。`action` 為 `LOG_ACTION_SAVE_NOW` 時加入後立即存檔 |
| `ADD_LOG(...)` | `add_log()` 的巨集別名 |
| `flush_log()` | 立即把緩衝中的 log 寫入檔案；緩衝為空時回傳 `true` |
| `FLUSH_LOG()` | `flush_log()` 的巨集別名 |
| `remove_log()` | 刪除 log 檔（不清除記憶體緩衝，建議在加入任何 log 前呼叫） |

回傳值語意：`add_log()` 以 `LOG_ACTION_SAVE_NOW` 觸發存檔、或 `flush_log()` 存檔時，若檔案無法開啟（例如目錄不存在），函式回傳 `false`，但 log 仍保留在緩衝中，修復原因後再呼叫 `flush_log()` 即可寫出，不需重新加入同一筆。若寫入中途失敗（例如磁碟滿），函式回傳 `false` 並捨棄該批緩衝，避免重試時重複寫入。

自訂 log 型別：新增型別時需同時完成三處，解析器才能自動推導 schema：

1. 定義型別編號：`#define LOG_DATA_TYPE_<NAME> (N)`，並更新 `LOG_DATA_TYPE_MAX`
2. 定義對應 struct：`typedef struct { ... } LOG_DATA_<NAME>;`（`<NAME>` 必須與型別後綴一致，解析器依名稱配對）
3. 定義大小巨集 `LOG_DATA_TYPE_<NAME>_SIZE (sizeof(LOG_DATA_<NAME>))`，並在 `litelog.h` 的 `litelog_expected_data_size()` 加上對應 case

支援的欄位型別：`uint8_t`、`int8_t`、`uint16_t`、`int16_t`、`uint32_t`、`int32_t`、`uint64_t`、`int64_t`、`float`、`double`、`char` 與 `char[N]`。不支援的型別（巢狀 struct、指標、非 char 陣列等）會讓解析器印出警告並把該筆 log 以 raw hex 呈現。

### 輸出範例

以下為範例輸出（由 `example.c` 寫入的 4 筆 log 經解析器轉換的結果；`log_time` 會依執行時間不同）：

```
[
    {
        "log_time": "2025-09-13 10:41:57",
        "log_level": "WARNING",
        "log_type": "EXAMPLE1",
        "cpu_usage": 45,
        "mem_usage": 30,
        "thread_count": 5
    },
    {
        "log_time": "2025-09-13 10:41:57",
        "log_level": "ERROR",
        "log_type": "EXAMPLE2",
        "src_ip": "10.0.0.1",
        "dst_ip": "8.8.8.8",
        "port": 8080
    },
    {
        "log_time": "2025-09-13 10:41:57",
        "log_level": "FATAL",
        "log_type": "EXAMPLE3",
        "name": "TestUser",
        "level": 1
    },
    {
        "log_time": "2025-09-13 10:41:57",
        "log_level": "INFO",
        "log_type": "MSG",
        "msg": "This is a test log message.\n\r"
    }
]
```

## 專案結構

| 檔案 | 說明 |
|---|---|
| `litelog.h` | header-only 程式庫：等級、型別、struct 定義與 `add_log()` / `flush_log()` / `remove_log()` |
| `example.c` | 範例程式：寫入 4 筆範例 log 並沖刷緩衝 |
| `parser.py` | Python 解析器：讀取 header 推導 schema，將 `log.bin` 轉成 JSON |
| `tests/test_api.c` | API 測試：參數驗證、fopen 失敗保留緩衝與復原、緩衝滿時重試 |
| `tests/test_multi_tu_main.c`、`tests/test_multi_tu_helper.c` | 多個 .c 檔同時 include header 的連結測試 |
| `tests/check_roundtrip.py` | Round-trip 檢查：比對解析出的 JSON 與預期值 |
| `Makefile` | 建置範例與執行測試 |
| `LICENSE` | MIT 授權條款 |

## 運作原理

- 每筆 log 在檔案中由 12-byte 檔頭加上 struct 原始位元組組成：`timestamp`（uint32）+ `level`（uint16）+ `type`（uint16）+ `data_size`（uint32），之後是 `data_size` bytes 的 struct 資料。
- C 端先把 log 累積在記憶體緩衝（預設 1024 筆），緩衝滿、`LOG_ACTION_SAVE_NOW` 或呼叫 `flush_log()` 時，以附加模式（`"ab"`）整批寫入 `log.bin`，寫入後釋放緩衝記憶體並重置索引（清除的是記憶體緩衝，檔案內容是附加而非覆寫）。
- Python 解析器以 regex 讀取 `litelog.h` 的 `#define`（等級與型別編號）與 struct 定義，依名稱把 `LOG_DATA_TYPE_<NAME>` 與 `LOG_DATA_<NAME>` 配對推導 schema，再逐筆解碼二進位 log 輸出 JSON。改 struct 後解析端自動跟上，不需手寫兩份對照表。
- 緩衝上限與檔名可用 `-DMAX_LOG_ENTRIES=...`、`-DLOG_FILE_NAME=...` 覆寫。

## 安全與限制

- 非執行緒安全：全域緩衝無鎖保護，多執行緒同時記錄需由呼叫端自行序列化。
- Header 的狀態為 static（每個編譯單位一份）：多個 .c 檔 include 不會連結錯誤，但每個 .c 檔有自己的緩衝；建議只在單一 .c 檔（或單一模組）呼叫記錄 API，`flush_log()` 才沖刷得到同一份緩衝。
- 依賴標準函式庫：每筆 log 以 `malloc` 配置記憶體，並使用 stdio 檔案 I/O 與 `time(NULL)`；不適合無 malloc / 無檔案系統的 bare-metal 環境（靜態緩衝與可插拔儲存後端為規劃中）。
- 平台假設：檔案格式假設小端序，且 struct 位元組含編譯器 padding；解析器以無 padding 的打包格式解碼，若 struct 實際大小與打包大小不一致（padding 或端序不同），該筆會以 raw hex 呈現並印出警告。大端序裝置產生的 log 目前無法正確解析。
- 格式無 magic、版本與校驗：檔案損毀後無法重新同步，解析器會在損毀處停止並以非零結束碼回報（格式版本化為規劃中）。
- 時間戳為 uint32_t 秒數（截斷 `time_t`），有 2038 年溢位問題。
- Log 檔以附加模式成長、無輪替機制，長期執行需自行管理檔案大小（rotation 為規劃中）。
- `remove_log()` 只刪除檔案，不清除記憶體緩衝；緩衝中若還有 log，下次存檔會重新建立檔案。

## 測試

```bash
make test
```

測試內容：

- Round-trip：建置並執行 `example.c` 產生 `log.bin`，以 `parser.py` 解析後由 `tests/check_roundtrip.py` 比對 JSON 欄位與預期值（等級、型別與各 struct 欄位）。
- API 測試（`tests/test_api.c`）：NULL / 零大小 / 錯誤大小 / 非法等級、型別、動作的參數驗證；以不存在的目錄觸發 fopen 失敗，驗證緩衝保留、緩衝滿時仍可重試，目錄建立後可復原寫入。
- 多檔 include 測試：兩個 .c 檔同時 include `litelog.h` 並連結，驗證無 multiple-definition 連結錯誤。

## 授權

MIT License，詳見 [LICENSE](LICENSE)。
