---
title: نموذج
---
# دليل كاتب للكتابة بالعربية

هذه فقرة فيها **خط عريض** و*خط مائل* و~~محذوف~~ و==مميز==، وفيها `npm run build()` ورابط إلى [الموقع](https://example.com/path?q=1&r=(2)) وعنوان مباشر https://example.com/docs/page.

كتابة Markdown سهلة في ٢٠٢٦ مع PDF، والأسعار من 10 إلى 20 دولارًا (تقريبًا).
سطر ثان من الفقرة نفسها.  
سطر بعد فاصل صريح.

An English paragraph between Arabic ones, with *emphasis*, **strong**, `code` and a [link to a heading](#القوائم-والمهام). It is long enough to wrap onto a second line when the page has its normal width.

`npm` أداة لإدارة الحزم، والفقرة عربية رغم أنها تبدأ بكلمة إنجليزية.

بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ ❤️ 😀

## القوائم والمهام

١. البند الأول
٢. البند الثاني
   - فرع أول
   - فرع ثان
     - فرع الفرع
٣. البند الثالث وهو طويل بما يكفي لينكسر على سطر ثان حتى نرى محاذاة السطر الثاني مع الأول تحت النص لا تحت الرقم

۵. پنج
۶. شش

- [x] مهمة منجزة
- [ ] مهمة باقية
- English item in an Arabic list

9. nine
10. ten

    A second paragraph in item ten.

## الجداول

| الاسم | العمر | Notes |
|:------|:-----:|------:|
| أحمد | ٣٠ | writes *Arabic* and English |
| ليلى | 25 | `x = 1` |

| Name | Value |
|---|---|
| A much longer cell that has to wrap because the table is as wide as the page and this text does not fit on one line | 1 |
| b | two |

## الشيفرة

```python
# تعليق عربي
def greet(name: str) -> str:
    """Say hello."""
    return f"مرحبا {name}" + str(42)  # a long comment that goes on and on past the right edge of the block
```

> اقتباس من سطر واحد.
>
> > اقتباس داخل اقتباس.

> [!WARNING]
> انتبه إلى هذا التحذير، وفيه `code`.

> [!TIP]
> An English tip.

***

نص له حاشية[^1] وأخرى[^note].

![صورة](sample.png)

![بعيدة](https://example.com/x.png)

<div align="center"><b>نص HTML</b> في الوسط<br>سطر آخر</div>

<!-- لا يظهر -->

### Heading level three
#### عنوان رابع
##### Fifth
###### Sixth

[^1]: نص الحاشية الأولى.
[^note]: The second footnote.
