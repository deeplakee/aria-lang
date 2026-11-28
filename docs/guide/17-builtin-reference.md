# 第 17 章 附录：内建参考

本章是速查手册：全局内建函数、标准库、各类型方法面、下标与切片规则、`type()` 返回名、常见错误
消息。教程正文（各章）讲了语义与惯用法，这里收口为表格。语法产生式以
[docs/grammar.txt](../grammar.txt) 为准。

## 全局内建函数（8 个）

| 函数 | 元数 | 行为 |
| :--- | :--- | :--- |
| `type(v)` | 1 | 返回 v 的类型名字符串（见下表） |
| `str(v)` | 1 | 返回 v 的可读渲染字符串（与 `println` 渲染同一套；对象可经 `__str__` 钩子定制，第 13 章） |
| `println([v])` | 0..1 | 打印 v（省参只输出换行），成功时返回 `nil`，写入失败时抛 `IoError` |
| `assert(cond[, msg])` | 1..2 | cond 为真返回 nil；为假抛 `AssertionFailed`。msg 为字符串时进错误消息，非字符串静默忽略 |
| `clock()` | 0 | 返回 f64 单调时钟秒数。**只有两次读数相减有意义**（起点未规定），用于自测耗时 |
| `Error(message[, code])` | 1..2 | 造一个异常对象（`type == "Exception"`）：`message` 为所给字符串原样；`code` 可选，整数错误码原样携带（`e.code()` 即其值）；实参类型不符报 `TypeMismatch`（见[异常章](14-exceptions.md)） |
| `is_a(value, target)` | 2 | target 必须为类；按 value 的真实所属类链检查身份，不读取用户成员；原始 nil/bool/数字返回 false |
| `is_subclass(derived, base)` | 2 | 两参必须为类；检查 derived 自身及父类链是否包含 base，包含自身，不执行用户代码 |

全部内建都是一等值，可以存进变量、当参数传。用户在模块顶层 `var` 同名绑定会遮蔽内建
（名字解析先查模块全局、再回退内建表），但别这么干。

`type()` 的返回名全集：

| 值 | 返回名 |
| :--- | :--- |
| 整数 / 浮点 / 字符串 / 布尔 / nil | `"Int"` / `"F64"` / `"String"` / `"Bool"` / `"Nil"` |
| 列表 / 映射 / 区间 / 迭代器 | `"List"` / `"Map"` / `"Range"` / `"Iterator"` |
| aria / 原生函数 | `"Function"` |
| 类 / 实例 | `"Class"` / `"Instance"`（不区分类名） |
| 模块 | `"Module"` |
| 标准流 | `"Stream"` |
| 协程 | `"Coroutine"` |
| VM 运行期错误装箱 | `"Exception"` |

## std:math 数学模块

用 `import "std:math" as math;` 导入。常量均为 `F64`，函数实参均接受 `Int` 或 `F64`。
`abs` 保留输入类型，分类谓词返回 `Bool`，其余函数返回 `F64`。

| 成员 | 行为 |
| :--- | :--- |
| `pi` / `e` | 圆周率 / 自然对数的底 |
| `tau` | 一周对应的弧度数，等于 `2 * pi`。 |
| `inf` / `nan` | 正无穷 / NaN |
| `abs(x)` | 绝对值。最小 `Int` 的绝对值超出整数范围，抛 `IntegerOverflow`。 |
| `floor(x)` / `ceil(x)` | 分别向下、向上取整。 |
| `trunc(x)` | 向零截去小数部分。 |
| `round(x)` | 取最近的整数值。正好在中点时向远离零的方向取整，如 `round(-2.5)` 得到 `-3.0`。 |
| `sqrt(x)` / `cbrt(x)` | 平方根 / 立方根。负数的平方根为 NaN，立方根保留负号。 |
| `pow(base, exponent)` | 幂运算。如 `pow(-1, 0.5)` 返回 NaN。 |
| `hypot(x, y)` | 以 `x`、`y` 为直角边的斜边长度，避免直接计算平方导致的中间上溢或下溢。 |
| `exp(x)` | 自然指数，即 `e` 的 `x` 次幂。 |
| `log(x)` / `log2(x)` / `log10(x)` | 以 `e`、2、10 为底的对数。零返回负无穷，负数返回 NaN。 |
| `sin(x)` / `cos(x)` / `tan(x)` | 正弦、余弦、正切，实参为弧度。 |
| `asin(x)` / `acos(x)` / `atan(x)` | 反正弦、反余弦、反正切，结果为弧度。`asin` 和 `acos` 在 `[-1, 1]` 之外返回 NaN。 |
| `atan2(y, x)` | 向量 `(x, y)` 与正 x 轴的夹角，按象限确定，结果在 `[-pi, pi]` 弧度内。 |
| `is_nan(x)` | NaN 返回 `true`，其余数值返回 `false`。 |
| `is_finite(x)` | 整数和有限浮点数返回 `true`，NaN 和正负无穷返回 `false`。 |
| `is_inf(x)` | 正负无穷返回 `true`，其余数值返回 `false`。 |

四种取整函数遇到 NaN 时返回 NaN，遇到无穷值时保留符号。

## std:io 标准流模块

用 `import "std:io" as io;` 导入。`io.stdin`、`io.stdout` 和 `io.stderr` 分别对应进程的标准输入、
标准输出和标准错误。

三个流共享 VM 内部的 `Stream` 类，脚本通过模块成员取得流值。`stdin` 可读，`stdout` 和 `stderr`
可写。方向不符时，调用方法会抛出 `IoError`。例如 `io.stdout.read_line()` 报
`Runtime: IoError stream is not readable`。

| 成员 | 行为 |
| :--- | :--- |
| `stream.access()` | 返回访问模式字符串。`"read_only"` 表示只读，`"write_only"` 表示只写，`"read_write"` 表示可读写。 |
| `io.stdin.read_line()` | 读一行并去掉 `LF` 或 `CRLF` 行尾。空行返回 `""`，末尾无换行的一行照常返回。输入耗尽后每次调用都返回 `nil`。 |
| `io.stdin.read_all()` | 读到 EOF，返回剩余文本并保留读到的换行。输入耗尽时返回 `""`。 |
| `io.stdout.print([value])` / `io.stderr.print([value])` | 有参数时按 `str(value)` 的规则渲染并输出。成功时返回 `nil`。 |
| `io.stdout.println([value])` / `io.stderr.println([value])` | 渲染并输出，再追加一个换行。省略参数时只写换行，返回 `nil`。 |
| `io.stdout.flush()` / `io.stderr.flush()` | 刷新对应流的输出缓冲，成功时返回 `nil`。 |

两种读取方式共享输入位置。读取是同步的，输入未就绪时会等待。全局 `println` 和 `io.stdout`
使用同一个输出流。交互提示可以先用 `io.stdout.print(prompt)` 输出，再用 `io.stdout.flush()` 刷新后读取。
Windows 控制台按当前输出代码页解释写入的文本。

读、写或刷新失败时抛可捕获的 `IoError`，消息包含操作和流名，例如
`Runtime: IoError cannot flush 'stdout'`。输出流通过访问检查后才渲染实参，渲染异常按原值传播。
缓冲的输出可能到调用 `flush()` 时才报告写入失败。需要在脚本中捕获此类错误时，在
`try` 中显式调用 `flush()`。独立解释器返回前会检查 stdout 和 stderr 的缓冲输出，
刷新失败时以退出码 1 退出。

独立解释器在 Unix 上忽略 `SIGPIPE`，断管由写入或刷新操作报告。嵌入 C++ 应用时，
信号策略由宿主指定。Unix 宿主可以忽略 `SIGPIPE`，macOS 宿主也可以为自己管理的输出描述符
启用 `F_SETNOSIGPIPE`，使写入断开的管道时能把错误交给脚本处理。

## std:fs 文件系统模块

用 `import "std:fs" as fs;` 导入。全部参数严格要求 `String`，不自动调用 `str()`。
先检查元数，再检查全部参数的类型，最后检查路径和执行操作。

| 函数 | 返回值 | 行为 |
| :--- | :--- | :--- |
| `read_file(path)` | String | 读到 EOF 并返回全部原始字节；空文件返回 `""`，目录报错。 |
| `write_file(path, data)` | nil | 文件不存在则创建，存在则截断，再写入全部 data。 |
| `append_file(path, data)` | nil | 文件不存在则创建，存在则追加全部 data；不自动添加换行。 |
| `exists(path)` | Bool | 目标存在返回 true，不存在返回 false。 |
| `is_file(path)` | Bool | 目标为普通文件返回 true；其他类型或不存在返回 false。 |
| `is_dir(path)` | Bool | 目标为目录返回 true；其他类型或不存在返回 false。 |
| `list_dir(path)` | List | 返回直接子项的名称字符串，按无符号字节序排序。 |
| `create_dir(path)` | Bool | 新建一层目录返回 true，已经是目录返回 false；父目录必须存在。 |
| `create_dir_all(path)` | Bool | 创建缺失的目录及父目录，发生创建返回 true，全部已经存在返回 false。 |
| `remove_file(path)` | Bool | 删除文件或链接返回 true，不存在返回 false；真实目录报错。 |
| `remove_dir(path)` | Bool | 删除真实空目录返回 true，不存在返回 false；文件、目录链接、非空目录报错。 |

读写保留 NUL、无效 UTF-8、BOM 以及 CRLF/LF，不进行内容解码或换行转换。空 data 仍会打开并
关闭文件，因此 `write_file(path, "")` 可以创建或清空文件。写入不自动创建父目录。

路径禁止空串和内嵌 NUL；相对路径以**进程当前工作目录**为基准，与相对模块导入的基目录不同。
不展开 `~`、环境变量或通配符，也不预先规范化路径。Windows 路径按 UTF-8 严格转换为宽字符，
目录项名称转换回 UTF-8，转换失败报错；Unix 路径与名称保留原始字节。

查询和读写跟随符号链接；悬空链接的三个查询结果为 false。路径中间组件不是目录、权限不足等
错误会抛异常，不会折为 false。`remove_file` 删除链接本身，包含指向目录的链接和 Windows
junction；`remove_dir` 只接受真实空目录。目录链接后的末尾分隔符不改变这一限制。

`list_dir` 包含隐藏项和链接，不含 `.`、`..`，不带传入目录前缀，不递归。枚举或名称转换失败
时抛异常，不返回部分列表。返回列表不持有打开的目录句柄。

文件系统操作同步执行，调用返回前完成关闭。操作失败抛可捕获的 `IoError`，消息包含操作、路径
和稳定的英文原因，例如 `Runtime: IoError cannot read file 'input.dat': permission denied`。
类型与元数错误分别使用 `TypeMismatch` 和 `WrongArity`；缓冲写入的刷新或关闭失败同样报告。

普通写入不保证原子替换或断电持久性，失败时文件可能已经改变。递归创建失败不回滚已创建的目录。
涉及多个系统调用的操作不提供并发事务保证。

## Coroutine 类方法（4 个）

内建类 `Coroutine`（经内建表解析，见第 16 章）。类方法对协程按名取用，`co` 一律指
协程值：

| 函数 | 元数 | 行为 |
| :--- | :--- | :--- |
| `Coroutine.create(fn)` | 1 | 以 aria 函数 fn 为体建协程（登记不执行），返新协程；原生函数或非函数值报 `TypeMismatch` |
| `Coroutine.resume(co[, v...])` | 1..∞ | 首启：其余实参作协程体实参（元数照查）；已挂起：至多 1 个载荷作 `yield` 表达式值。返回 yield 值，协程体完成时返回其返回值 |
| `Coroutine.yield([v])` | 0..1 | 挂起当前协程，v 作恢复侧 `resume` 表达式的值；可从任意调用深度发起；主上下文调用报 `YieldOutsideCoroutine` |
| `Coroutine.status(co)` | 1 | 返回状态拼写串：`"suspended"` / `"running"` / `"normal"` / `"done"` / `"failed"` |

`co` 非协程报 `TypeMismatch`。

## 模块与类的成员范围

模块点号只查模块自己的成员。类点号只查自身及父类的声明成员。类型归属与类继承关系使用
`is_a()` 和 `is_subclass()`。

## string 方法面（18 个 + 6 个算子钩子）

字符串不可变，所有变换产新串。除 `codepoint_at`（码点序号）外，下标与长度一律**字节域**。

| 方法 | 行为 |
| :--- | :--- |
| `String(v)` 类调用 | 转换构造：任意值经可读渲染转成字符串（与 `str()` 同域）；恰收 1 元 |
| `upper()` / `lower()` | ASCII 大小写转换 |
| `trim()` | 去首尾 ASCII 空白 |
| `split([sep])` | 带 sep：按分隔符切、保留空段；无参：按连续空白切、丢空段 |
| `find(sub)` | 子串首现字节下标，未命中返 `nil` |
| `contains(sub)` | 子串判定 |
| `replace(old, new)` | 全部替换；old 为空串报 `EmptyPattern` |
| `substring(start[, end])` | 字节区间 `[start, end)`，end 省略到尾；不收负数，越界 / `end < start` 报 `IndexOutOfBounds` |
| `starts_with(p)` / `ends_with(s)` | 前缀 / 尾缀判定 |
| `size()` | 字节数（码点数用 `chars().size()`） |
| `is_empty()` | 空串谓词 |
| `chars()` | 逐码点切出的单字符列表（非法字节产替换码点） |
| `codepoint_at(i)` | 第 i 个码点的码点值 |
| `to_int()` | 整串十进制整数解析，失败返 `nil` |
| `to_float()` | 整串浮点解析（收 `1e3` 形态），失败返 `nil` |
| `iter()` | 码点域迭代器 |

算子钩子（内建形态，见第 13 章）：`__add__`（两侧皆 String 的 `+`）、`__mul__`（String *
非负整数 Int 的重复）、`__lt__` / `__le__` / `__gt__` / `__ge__`（无符号字节序比较）。

## list 方法面（15 个 + 2 个算子钩子）

变更方法一律**就地改**；返回值列明。

| 方法 | 行为 |
| :--- | :--- |
| `List(...)` 类调用 | 工厂构造：实参即元素（0+ 元），`List()` 空表 |
| `push(x)` | 追加末尾，返 nil |
| `pop()` | 移除并返回末元素；空表报 `IndexOutOfBounds` |
| `insert(i, x)` | 位置 i 前插入；负数从尾计数，`i == size` 合法（即追加） |
| `remove(x)` | 移除**全部** `==` 命中元素，返是否命中（Bool） |
| `remove_at(i)` | 按位置移除并返回元素；负数从尾计数 |
| `clear()` | 原地清空，返 nil |
| `sort()` | 就地稳定升序；限全数值或全字符串，混域报 `TypeMismatch`；NaN 排最前 |
| `reverse()` | 就地整段反转，返 nil |
| `find(x)` | 首个 `==` 命中下标，未命中返 `nil` |
| `contains(x)` | `==` 成员判定 |
| `size()` / `is_empty()` | 元素数 / 空表谓词 |
| `join(sep)` | 按当前长度与下标渲染元素，以 sep 连接实际片段产新串；渲染期间修改源列表会影响后续读取 |
| `iter()` | 元素迭代器 |

算子钩子（内建形态，见第 13 章）：`__add__`（两侧皆 List 的 `+`，产浅拷新表）、`__mul__`
（List * 非负整数 Int 的重复，产新表；乘数校验同 string）。

## map 方法面（11 个）

键判等一律 `===`（第 7 章）。

| 方法 | 行为 |
| :--- | :--- |
| `Map()` 类调用 | 工厂构造空表；只收 0 元，带实参报 `WrongArity` |
| `size()` / `is_empty()` | 键值对数 / 空表谓词 |
| `has(key)` | 键存在判定 |
| `get(key)` | 读值，未命中返 `nil`（与「值为 nil」不可分，分辨用 `has`） |
| `keys()` / `values()` / `pairs()` | 各铸新列表快照；`pairs()` 元素是 `[k, v]`；**顺序未规定** |
| `remove(key)` | 移除命中键，返是否命中（Bool） |
| `clear()` | 原地清空，返 nil |
| `iter()` | 迭代器，每步产出 `[k, v]`；不检测源 Map 的修改，增删键或清空后不保证正常遍历；覆写已有值允许继续遍历 |

## range 与 iterator

| 类型 | 方法 | 行为 |
| :--- | :--- | :--- |
| range | `Range(a)` / `Range(a, b)` 类调用 | 工厂构造：等价 `a...`（无上界）/ `a...b`（不含上界），端点须整数 |
| range | `iter()` | 整数迭代器（方向由端点定） |
| iterator | `Iterator(src)` 类调用 | 工厂构造：按源类型铸迭代器，只收 string / list / map |
| iterator | `has_next()` | 是否还有值 |
| iterator | `next()` | 取下一值并推进；耗尽后再调报 `IterationExhausted` |

## 下标与切片速查

| 类型 | 整数下标 | range 下标（切片） |
| :--- | :--- | :--- |
| list | 读写皆可；负数从尾计数；越界报错；写不自动增长 | 产新表只读；闭 / 半开 / 无上界 / 负端点 / 倒序段；端点越界报错（起点恰等长度合法） |
| string | 读：切出单字节串；负数从尾计数 | 与 list 同口径（字节域、倒序段） |
| map | 任意值键、`===` 判等；读 miss 报 `KeyError`；写 miss 即新增 | 无 |

无步长切片；`substring` 是方法不是下标，且不收负数。

## 常见错误消息速查

编译期错误带 `文件:行:列:` 位置，前缀 `Syntax:` / `Semantic:`；程序不执行。常见样例：

```text
hello.aria:1:9: Syntax: UnterminatedString unterminated string: line break in literal
hello.aria:1:10: Syntax: InvalidEscape invalid escape sequence '\q'
hello.aria:1:12: Syntax: ExpectedExpression expected expression, got '.'
hello.aria:1:15: Syntax: DefaultAfterPlain non-default parameter after default parameter
hello.aria:1:14: Syntax: VarargsNotLast varargs '...' must be the last parameter
hello.aria:1:9: Semantic: NumberOutOfRange integer literal 140737488355328 out of range
hello.aria:1:11: Semantic: BreakOutsideLoop 'break' outside loop
hello.aria:1:27: Semantic: SuperOutsideMethod 'super' outside method
hello.aria:1:1: Semantic: TryWithoutHandler 'try' requires a catch clause
```

运行期错误前缀 `Runtime:`（用户与 VM 错误）/ `Internal:`（assert 失败）/ `Resource:`
（模块加载失败），未捕获时附逐帧 `at 名字 (文件:行)` 堆栈跟踪。常见样例（省略堆栈行）：

```text
Runtime: DivisionByZero integer division by zero
Runtime: ModuloByZero integer modulo by zero
Runtime: IndexOutOfBounds list index 5 out of range
Runtime: IndexOutOfBounds slice range 1..9 out of range
Runtime: IndexOutOfBounds pop from empty list
Runtime: IndexOutOfBounds substring range 3..9 out of range
Runtime: KeyError map key not found: "nope"
Runtime: TypeMismatch __add__ requires two strings, got String and Int
Runtime: TypeMismatch __mul__ requires a non-negative integer, got -1
Runtime: TypeMismatch operator '<' requires numbers, got Int and String
Runtime: TypeMismatch range bounds must be integers, got F64 and Int
Runtime: TypeMismatch cannot inherit from built-in class 'List'
Runtime: TypeMismatch receiver must be a list, got Class
Runtime: TypeMismatch list index must be an integer, got Range
Runtime: TypeMismatch type Module does not support field assignment
Runtime: TypeMismatch sort requires all numbers or all strings, got Int and String
Runtime: TypeMismatch argument must be a coroutine, got Int
Runtime: TypeMismatch argument must be a number, got String
Runtime: IntegerOverflow integer result out of range
Runtime: UndefinedVariable undefined global 'nope'
Runtime: UndefinedProperty <class Box> has no member '__add__'
Runtime: UndefinedProperty <module util> has no member 'absent'
Runtime: WrongArity function expects 2 arguments, got 1
Runtime: MatchNoArm no arm matched
Runtime: IterationExhausted iterator exhausted
Runtime: StackOverflow call frame stack overflow
Runtime: CallNonCallable type Int does not support '__call__'
Runtime: EmptyPattern split separator must not be empty
Runtime: EmptyPattern replace pattern must not be empty
Runtime: ResumeDeadCoroutine cannot resume a dead coroutine
Runtime: ResumeNonSuspendedCoroutine cannot resume a non-suspended coroutine
Runtime: YieldOutsideCoroutine cannot yield outside a coroutine
Internal: AssertionFailed assertion failed
Resource: ModuleNotFound module not found: 'nope'
```

## 去处

- 语法产生式：[docs/grammar.txt](../grammar.txt)。
- 实现与构建：仓库根 `README.md`。
- 本章缺的东西（`enumerate` 一类迭代辅助、更多 range 方法）语言层尚未提供，教程不预先
  书写。

---

[上一章：协程](16-coroutines.md) · [返回目录](README.md)
