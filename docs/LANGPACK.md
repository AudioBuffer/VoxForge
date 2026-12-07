# .vsfg 语言扩展包

`.vsfg` 是 ZIP 换壳（store 或 deflate 均可），给引擎补充全部原生文案与图片资源。

## 结构

```
manifest.ini      id=ja / name=日本語 / version=1
lang/ja.txt       key=value 每行一条
images/*          可选
```

## 必须覆盖的 69 个 key

| 分组 | 数量 | 前缀 |
|---|---|---|
| 告警 | 5 | msg_ |
| 菜单 | 7 | menu_ |
| 按钮 | 18 | btn_ |
| 面板标签 | 17 | lbl_ |
| 设置项 | 5 | set_ |
| 状态 | 8 | stt_ |
| 对话框 | 4 | dlg_ |
| 快捷键描述 | 4 | sc_ |

完整清单见 `src/i18n.h` 的 `i18nKeys()`——这是唯一事实来源。

## 内置语言

zh / en / ja / ko / th 已内置（各 69 条），可导出为模板：

```bash
./kt_lang --export ja resources/lang/ja.vsfg
```

## 完整性校验

```bash
./kt_lang pack.vsfg          # 显示 覆盖 N/69、缺哪些
./kt_lang pack.vsfg --strict # 不完整时返回非零（CI 用）
```

## 不完整时的行为

`kt_lint --lang-pack pack.vsfg` 检测到缺口会询问：

```
语言包 xx 支持不全：缺 19/69 项
是否加载并用内置文案补齐？[y/N]
```

答 `y` 加载（缺失项回退内置），答 `N` 放弃用内置语言。

## 载入优先级

`--lang-pack` > `VOXFORGE_LANG` > `LC_ALL`/`LANG`（en* 走英文）> 中文兜底
