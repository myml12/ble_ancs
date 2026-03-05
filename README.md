# BLE ANCS クライアント

ESP32 系ボードを **ANCS（Apple Notification Center Service）** 対応の BLE ペリフェラルとして動かし、**iPhone の通知内容をシリアルログに表示する**サンプルである。

---

## このプロジェクトでできること

- **iPhone の通知を ESP32 で受信して表示する**
  - メール・メッセージ・SNS・着信など、iPhone に届いた通知の「概要」をシリアルモニタに出力する。
- **表示する内容の例**
  - アプリ名（Identifier）
  - タイトル（Title）
  - サブタイトル（Subtitle）
  - 本文（Message）
  - メッセージ長（MessageSize）
  - 日時（Date）
- 着信通知も他の通知と同様に内容を取得・表示するだけで、通話の受け／拒否は iPhone 側で行う。
- **「削除された通知」は扱わない**
  - 通知が削除されたイベント（Removed）は無視し、新規・更新（Added / Modified）のみ処理する。

---

## 必要なもの

- **ESP32 系ボード**  
ESP32 / ESP32-C2 / ESP32-C3 / ESP32-C5 / ESP32-C6 / ESP32-S3 など、ESP-IDF でサポートされているチップ。
- **iPhone**（iOS、ANCS 対応）
- **nRF Connect などの BLE アプリ**  
iPhone の「設定 → Bluetooth」には ANCS デバイスは出ないため、接続には BLE スキャンアプリが必須である。
- **USB ケーブル**（書き込み・シリアル表示用）
- **PC**  
ESP-IDF がセットアップされていること。

---

## ビルドと書き込み

1. **ターゲットを指定**
  ```bash
   idf.py set-target esp32s3
  ```
2. **ビルド・書き込み・シリアルモニタ**
  ```bash
   idf.py -p /dev/cu.usbserial-XXXX flash monitor
  ```

---

## iPhone との接続手順

**重要:** ANCS 対応の BLE ペリフェラルは **iPhone の「設定 → Bluetooth」には表示されない**。  
接続するには **nRF Connect** などの BLE スキャン／接続アプリを使う必要がある。

1. ESP32 にファームを書き込み、シリアルモニタを開く。
2. 起動後、ログに **デバイス名「nimble-ancs」と BLE アドレス** が表示される。
3. iPhone に **nRF Connect**（Nordic Semiconductor 製）などの BLE アプリをインストールする。
4. アプリでスキャンを開始し、一覧に **「nimble-ancs」** が出たらタップして接続する。
5. ペアリング時に **パスキー「123456」** を入力する（表示される場合）。
6. 接続が完了すると、このあと iPhone に届く通知がシリアルログに表示される。

---

## シリアルログに表示される内容の例

通知が届くと、次のような形式で出力される。

```
I (xxxxx) NimBLE_ANCS: EventID:New message EventFlags:0x10 CategoryID:Social ...
I (xxxxx) NimBLE_ANCS: recevice Notification Attributes response Command_id 0 NotificationUID 38
I (xxxxx) NimBLE_ANCS: Identifier: jp.naver.line
I (xxxxx) NimBLE_ANCS: Title: 送信者名
I (xxxxx) NimBLE_ANCS: Message: メッセージ本文
I (xxxxx) NimBLE_ANCS: MessageSize: 42
I (xxxxx) NimBLE_ANCS: Date: 20260305T152035
```

- **EventID** … 新規(New message) / 更新(Modified message) など。
- **CategoryID** … Social / Email / IncomingCall などのカテゴリ。
- **Identifier** … アプリのバンドルID（例: jp.naver.line）。
- **Title / Subtitle / Message** … 通知のタイトル・サブタイトル・本文（日本語も UTF-8 で表示）。

---

## 技術的な補足

- **ANCS** は Apple が定めた BLE の GATT サービスであり、UUID `7905F431-B5CE-4E99-A40F-4B1E122D00D0` で提供される。
- 本サンプルは **NimBLE** スタックを使い、ESP32 を **ペリフェラル（通知を受け取る側）** として動作させている。
- 通知の詳細データは **Data Source** で複数パケットに分けて届くため、**受信を 1 秒分バッファし、まとめてからパース**しており、日本語などの UTF-8 が途中で切れて文字化けしないようにしている。
- 切断後は自動でアドバタイズを再開するため、**nRF Connect などのアプリから再度「nimble-ancs」を選択すれば再接続できる**。Bluetooth一覧からペアリングを解除しないと再接続できない場合がある（現在対応中）

---

## 依存関係

- **ESP-IDF**（v5.x 推奨）
- **nimble_peripheral_utils**  
`main/idf_component.yml` で、ESP-IDF のサンプル共通コンポーネント（`${IDF_PATH}/examples/bluetooth/nimble/common/nimble_peripheral_utils`）を参照している。  
`idf.py build` 時に自動で参照される。

---

## 対応ターゲット

ESP32 / ESP32-C2 / ESP32-C3 / ESP32-C5 / ESP32-C6 / ESP32-C61 / ESP32-H2 / ESP32-S3