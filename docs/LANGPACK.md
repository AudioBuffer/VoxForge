# .vsfg 语言扩展包格式

`.vsfg` 本质是 ZIP 换壳，用于给引擎补充界面/告警文案与图片资源。

## 包结构

```
manifest.ini
lang/<id>.txt
images/*            （可选）
```

## manifest.ini

```
id=ja
name=日本語
version=1
```

## lang/<id>.txt

每行 `key=value`，`#` 开头为注释：

```
msg_unit_mismatch=秒とミリ秒が不一致のため修正しました 元の値=
```

## 载入顺序

1. `--lang-pack <file.vsfg>` 参数
2. `VOXFORGE_LANG` 环境变量
3. `LC_ALL` / `LANG`（`en*` 走英文）
4. 兜底：内置中文

## 工具

```bash
./kt_lang resources/lang/ja.vsfg        # 检查包内容
./kt_lint in.dsl --lang-pack ja.vsfg    # 用该包输出告警
```

## 已支持的 key

| key | 说明 |
|---|---|
| `msg_unit_mismatch` | 双单位不一致修正提示 |
