# BLE ANCS クライアント

ESP32 系ボードを **ANCS（Apple Notification Center Service）** 対応の BLE ペリフェラルとして動かし、**iPhone の通知内容をシリアルログに表示する**サンプルです。

---

## このプロジェクトでできること

- **iPhone の通知を ESP32 で受信して表示する**
  - メール・メッセージ・SNS・着信など、iPhone に届いた通知の「概要」をシリアルモニタに出力します。
- **表示する内容の例**
  - アプリ名（Identifier）
  - タイトル（Title）
  - サブタイトル（Subtitle）
  - 本文（Message）
  - メッセージ長（MessageSize）
  - 日時（Date）
- **着信は自動では拒否しない**
  - 着信通知も他の通知と同様に内容を取得・表示するだけで、通話の受け／拒否は iPhone 側で行います。
- **「削除された通知」は扱わない**
  - 通知が削除されたイベント（Removed）は無視し、新規・更新（Added / Modified）のみ処理します。

---

## 必要なもの

- **ESP32 系ボード**  
  ESP32 / ESP32-C2 / ESP32-C3 / ESP32-C5 / ESP32-C6 / ESP32-S3 など、ESP-IDF でサポートされているチップ。
- **iPhone**（iOS、ANCS 対応）
- **USB ケーブル**（書き込み・シリアル表示用）
- **PC**  
  ESP-IDF がセットアップされていること。

---

## ビルドと書き込み

1. **ターゲットを指定**
   ```bash
   idf.py set-target esp32c3
   ```
   （使うチップに合わせて `esp32` / `esp32s3` などに変更）

2. **ビルド・書き込み・シリアルモニタ**
   ```bash
   idf.py -p /dev/cu.usbserial-XXXX flash monitor
   ```
   - ポート名は環境に合わせて変更してください。
   - シリアルモニタ終了は `Ctrl + ]`。

---

## iPhone との接続手順

1. ESP32 にファームを書き込み、シリアルモニタを開く。
2. 起動後、ログに **デバイス名「nimble-ancs」と BLE アドレス** が表示される。
3. iPhone の **設定 → Bluetooth** を開く。
4. 一覧に **「nimble-ancs」** が出たらタップして接続。
5. ペアリング時に **パスキー「123456」** を iPhone に入力する（表示される場合）。
6. 接続が完了すると、このあと iPhone に届く通知がシリアルログに表示されます。

---

## シリアルログに表示される内容の例

通知が届くと、次のような形式で出力されます。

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

- **ANCS** は Apple が定めた BLE の GATT サービスで、UUID `7905F431-B5CE-4E99-A40F-4B1E122D00D0` で提供されます。
- 本サンプルは **NimBLE** スタックを使い、ESP32 を **ペリフェラル（通知を受け取る側）** として動作させています。
- 通知の詳細データは **Data Source** で複数パケットに分けて届くため、**受信を 1 秒分バッファし、まとめてからパース**しており、日本語などの UTF-8 が途中で切れて文字化けしないようにしています。
- 切断後は自動でアドバタイズを再開するため、**iPhone の設定から再度「nimble-ancs」をタップすれば再接続**できます。

---

## 依存関係

- **ESP-IDF**（v5.x 推奨）
- **nimble_peripheral_utils**  
  `main/idf_component.yml` で、ESP-IDF のサンプル共通コンポーネント（`${IDF_PATH}/examples/bluetooth/nimble/common/nimble_peripheral_utils`）を参照しています。  
  `idf.py build` 時に自動で参照されます。

---

## トラブルシューティング

| 現象 | 対処 |
|------|------|
| iPhone の Bluetooth 一覧に「nimble-ancs」が出ない | シリアルログでアドレスが表示されているか確認。ESP32 を再起動して再度アドバタイズを待つ。 |
| 接続直後に切断される（reason=531 など） | 一度 iPhone の Bluetooth 設定で「nimble-ancs」を「このデバイスを忘れる」で解除し、再度ペアリングし直す。 |
| 通知が表示されない | iPhone の「設定 → 通知」で、対象アプリの通知が有効か確認。ANCS は「通知センター」に載る通知を対象にします。 |
| 日本語が文字化けする | シリアルモニタのボーレートと ESP-IDF の設定（menuconfig の UART / XTAL 等）が一致しているか確認。 |

---

## 対応ターゲット

ESP32 / ESP32-C2 / ESP32-C3 / ESP32-C5 / ESP32-C6 / ESP32-C61 / ESP32-H2 / ESP32-S3
