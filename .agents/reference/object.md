---
name: aria-object
description: aria 解释器 object 层模块参考：Object 基类与 is<T>/as<T>/try_as<T> 约定、ObjString（SSO+intern）、ObjFnProto（含捕获描述表 UpvalueDesc）、ObjFunction/ObjUpvalue（闭包）、ObjClass/ObjInstance/ObjBoundMethod（类）、ObjList/ObjMap/ObjRange（集合值）、object/iterator 迭代器族、ObjException、ObjModule、ObjStream、AriaExeContext 执行上下文本体与 ObjMovement GC 对象壳（文件住 runtime 层）。读写 src/object/** 或涉及对象子类型、GC 根纪律、intern 驻留时使用。
paths:
  - "src/object/**"
---

# object 层模块参考

本层只做**对象的表示与协议**。公共协议约束集中在 `Object.hpp`；派生类只注释语义差异与工厂的特殊前置条件。本文件收类型地图、协议缝与跨类型规则，不在每个类型旁重复通用约定。

所有 GC 对象的本体均不可复制、不可移动，四个特殊成员由 `Object` 统一删除，派生类不重复声明。
`Value` 的按值复制只复制值或对象引用，不复制对象本体。遗漏防护的风险见
[对象笔记](../notes/object/objstring.md)。

## 类型地图

- `Object`（`object/Object.hpp`）：所有 GC 对象的基类。用 `ObjType` 枚举（独立头 `object/ObjType.hpp`）、地址哈希（可变对象）/ 内容哈希（不可变对象）两类 ctor、`is<T>`/`as<T>`/`try_as<T>`、协议虚函数族（见下）。两 ctor 即「缓存哈希」的**构造期分发**--不可变对象传算好的内容哈希、可变对象取地址哈希；故 `hash_` 留在基类，查询期直接 `o->hash()`，无需按类型分发的自由函数。
- `Object::type_name()` 非虚，纯由 `type_` 决定；类型名映射单一来源 = `to_string(ObjType)`，全项目类型名 PascalCase（原语 `Nil`/`Bool`/`Int`/`F64`/`Obj`，对象 `String`/`Function`/...）。
- `Object.hpp` include `value/Value.hpp`：基类的**成员访问 / 运算符协议虚函数**签名需要 `Value` 完整类型（Value.hpp -> boxing 头 -> common.hpp，不依赖 Object，无 include 环；子类型头早已经 AriaHashTable 等 value 头拉入 Value，非新增暴露）。
- `ObjString`（`ObjString.hpp`）：不可变 SSO 字符串、内容哈希、intern 驻留。调试 repr 保留引号与转义，
  显示由 String 类的 __str__ 返回原文。创建统一走 new_string：等价内容共享对象，两段重载先查后拼，
  接管重载负责缓冲的后续释放；hash 参数须与内容一致。
- `ObjFnProto`（`ObjFnProto.hpp`）：GC 托管的函数原型，`ObjType::FN_PROTO`（类型名 `FnProto`），经 `new_fn_proto` 创建；`CodeUnit` 值成员 + 所属模块 + 名 + 元数（固定 / 必传 / varargs 三量）+ 捕获描述表 `UpvalueDesc`。存于 Value 常量池，不直接作为运行期函数值调用。
- `ObjUpvalue`（`ObjUpvalue.hpp`）：闭包「捕获即引用」的载体（open 指值栈槽 / closed 自持值）。
- `ObjFunction`（`ObjFunction.hpp`）：唯一运行期函数对象，`ObjType::FUNCTION` / 类型名 `Function`；内联 `std::variant` 保存原生载荷（名称 + C++ 函数指针 `NativeFn`）或 aria 载荷（`ObjFnProto*` + upvalue 数组），`is_native()` 查询载荷，`proto()` / `upvalues()` 仅用于 aria 载荷、`fn()` 仅用于原生载荷。共同持 `defining_class_`，经 `new_function` 重载工厂创建；`trace` 只遍历活动载荷和定义类。
- `ObjClass`（`ObjClass.hpp`）：def 类的运行期载体（类级静态表 + superclass 单链，实例字段不在类上）。
- `ObjInstance`（`ObjInstance.hpp`）：类实例化的产物（所属类 + 实例字段表）。
- `ObjBoundMethod`（`ObjBoundMethod.hpp`）：非空 `ObjFunction*` + `Value` 接收者。GC 分别标记函数对象和接收者；内容相等比较函数指针与接收者身份。
- `ObjModule`（`ObjModule.hpp`）：模块 = 命名空间（一个源文件一个模块），非类。
- `ObjStream`（`ObjStream.hpp`）：宿主流的 GC 对象壳（`ObjType::STREAM`），语言面 `type(stream)` 返回 `"Stream"`。
- `ObjException`（`ObjException.hpp`）：VM 检测错误 / 原生报错的装箱载荷；注意 aria 的 `throw` 抛任意 `Value`，不限定本类型。成员解析委托 Exception bootstrap 类（`ctx.exception_class()`，沿链达 Object 根；`message`/`code` face 经此触达、按接收者分派：本类型读原生成员，链上实例经 `load_field` 读 `_message`/`_code` 字段；与其他内建对象经上下文访问器取自身 bootstrap 类同款，本类不持类指针）。`code_` 是错误码数字（i64 单一存储：VM 报错 = 注册表序号，`Error(msg, code)` 码参 = 用户所给 int），双视图消费：`code()` 转 ErrorCode（C++ 消费方，VM 路径 cast 保真）、`numeric_code()` 保 i64（语言面）。
- `ObjList` / `ObjMap` / `ObjRange`：`[...]` / `{...}` / `a..b` 字面量的运行期载体。
- 迭代器族（`object/iterator/`）：`ObjIterator` 基类 + 每源一个小子类 `ObjListIterator` / `ObjStringIterator` / `ObjMapIterator` / `ObjRangeIterator`。
- `ObjMovement`（`runtime/ObjMovement.hpp`，文件住 runtime 层）：执行上下文的 GC 对象壳（`Object` 与执行上下文本体 `AriaExeContext` 多继承、唯一派生、零自有数据成员，`ObjType::MOVEMENT`，主上下文与协程统一本型，主上下文为 ctor 首笔分配的唯一实例）。`type_name()`/语言面 `type(co)` 报 `Coroutine`（`Object::type()` 本身返 `ObjType::MOVEMENT`）、`repr()` 报 `<coroutine {状态小写拼写}>` 动态形（`ExecState` 五态：suspended/normal/running/done/failed，`status` 直接投影 `state_` 不做谓词派生；主上下文亦参与换位但无人读）。类型成员查询已 override（Coroutine 类链直取），普通成员读继承基类委托，下标/算子协议落基类默认（身份判等、不支持）--coroutine 值的可取行为。执行状态与机器全住基类；trace 自标基类状态（值栈/帧/开链/挂起载荷）并经 `mark_object(previous_)` 沿 resume 链级联；机制细节见 runtime.md。
- `EqualGuard.hpp` / `PrintGuard.hpp`：递归 `equals` / `repr` 的 thread_local 环守卫（容器入口挂；命中即视为相等 / 截断 `[...]`）。
- `value/ObjBridge.hpp`：Value↔Object 耦合辅助的收口头（`try_as_obj<T>`、`try_as_method`）。

## 协议虚函数族

声明在 `Object.hpp`，基类默认体在 `Object.cpp`（出声明因 `ctx.fail` 是 runtime/AriaExeContext.hpp 内模板、本头不可反向 include 它）。

**类型头声明序**（各子类型统一，`.cpp` 定义序同序）：特殊成员（ctor / dtor）-> 非虚访问器与写入器 -> `Object` 协议 override（**严格按 `Object.hpp` 的声明序**：`trace`、`size`、`equals`、`repr`、`load_field_from_class`、`load_field`、`load_field_bound`、`store_field`、`load_index`、`store_index`）-> 本类型自有虚函数（如 `ObjIterator` 的 `has_next` / `next`）-> private 辅助函数 -> **数据成员（类定义收尾）**。故每个类恒为「一个 public 段 + 一个收尾的 private 段」（`ObjIterator` 收尾段是 protected，它是抽象基类）。

**仅类型内部消费的辅助留 private**（`ObjString::slice`、`ObjList::slice`），不按「可能有用」外放；`ObjClass::find_field` 是**公开**的纯查询原语（沿 super 链、无分配、不 fail），实例链腿与元类腿两路消费。const 重载的容器访问器按实际消费面取舍。`Object` 的四个字段（GC 侵入式链的 `next_` + `hash_` / `type_` / `is_marked_`）同样收在收尾 private 段，GC 取字段级访问经 `friend class GC`（sweep / free_all 直接取 `&next_` 摘链，链头 `objects_head_` 住 GC；其余三字段对外只经访问器）；**子类新增成员不得复用这四个名字**（`ObjUpvalue::next_open_` 就是为此避让）。

### 错误与文案契约

- **错误通道 = 原生契约模型**：协议签名一律收 `AriaExeContext&` 单一句柄（分配经 `ctx.gc()`、报错一行 `ctx.fail(code, fmt, ...)`）。
- 协议失败时**自己 fail**--载荷入传入 ctx 自身的挂起错误寄存器（VM 侧保证传入的就是当前上下文；构造即入寄存器即被根 tracer 标根，无「返回值在途」的白色无根窗口），**返回值只留信号**：
  - load 族 `Opt<Value>`：nullopt ⟺ 已 fail；somed 才是命中，命中 nil 亦 somed。
  - store 族 `bool`：false ⟺ 已 fail；失败出口经 `FailSignal` 哨兵一行化--override 一律 `return ctx.fail(...)`，哨兵按站点返回类型转 nullopt / false / nullptr。
- 该模型与 native fn 的 bool 契约、`call_value` 族同构，对齐 CPython PyErr 模型。
- **消息文案由最知道语境的一方就地烘焙**（同 CPython listobject.c）：各 override 用自身细节拼（渲染值走调试渲染 `repr`）。
- 组合场景（实例委托类链、super 站点）直接**委托协议** `ObjClass::load_field`--命中值原样回传，miss 的类措辞 fail 随协议传播（成员表在类链上，文案随宿主，组合方不重复烘焙）。
- 契约纪律：至多 fail 一次、fail 后立即返回；调用方（VM）保证接收者「栈即根」（peek 不弹）跨协议内 GC 点。
- 基类 `load_field` 默认委托 `load_field_from_class`，后者默认报成员不存在；`load_field_bound` 默认查询 `load_field` 并仅绑定实例方法，其他值原样返回。写入与下标协议的基类默认体报不支持，fail 后返失败信号。

### 成员与算子协议

- **① `load_field` / `store_field`**：命名成员的裸查找与写入协议。`load_field` = 裸查找原语（返回命中原值、永不铸 `ObjBoundMethod`、命中零分配），供 `run_prepare_method` 在实参求值前解析普通成员，也供绑定读取使用；`store_field` = 裸写入。指令侧的落点分两处：`LOAD_FIELD` 走 `load_field_bound`（②），`STORE_FIELD` 走 `store_field`；VM 不按子类型 switch 分型。算子与隐式调用钩子直接走 `load_field_from_class`（④）。基类默认委托 `load_field_from_class`；仅 `ObjInstance` / `ObjClass` / `ObjModule` 为独立成员规则重写 `load_field`，其余类型继承默认委托。
- **② `load_field_bound`**：命名成员的绑定读取，消费方为 `run_load_field`/`run_load_this_field`。基类默认调用 `load_field`，从命中值取出 `ObjFunction*`，仅对带方法标记的函数创建绑定当前对象的 `ObjBoundMethod`，其他值原样返回。仅三类保留独立策略：`ObjInstance` 先返回字段原值、再对类链方法绑定；`ObjClass`/`ObjModule` 直接委托各自 `load_field`，保持声明命名空间中的值不绑定。新增独立成员规则时须同时审视绑定策略，不能在丢失查询来源后默认绑定本地字段。
- **③ `load_index` / `store_index`**：下标读写协议（VM 侧执行体 `run_load_index` / `run_store_index`）。容器 override 直接 `ctx.fail` 自选错误码（IndexOutOfBounds / KeyError），错误细节（越界值、键）就地拼进文案。**list 有一条绕过协议的快路径**：`run_load_index`/`run_store_index` 先试 `try_list_load_fast_dispatch`/`try_list_store_fast_dispatch`（`is<ObjList>() && 键为 int && resolve_index 命中`），命中即直接读写 `elements()`，未命中才落虚协议。两条路径共用 `util::resolve_index`；快路径不报错，越界与类型错误由对象协议统一构造。
- **④ 魔术咨询口 `load_field_from_class`**：从所属 class 起查的成员载入（**值本地状态出局**：实例 fields / 模块 globals 等不参与）；错误契约同 `load_field`（nullopt ⟺ 已 fail），miss 措辞按宿主类型就地烘焙。实例与内建对象可将它用于成员读的类链腿；module/class 的普通成员缺席不再委托本口。override 族映射在各宿主 override 内静态定型（无运行期 switch）：`ObjInstance` 自 `class_` 模板链、类值自 `Class` 元类链、内建/函数族/模块/协程自各自 bootstrap 单例链、未提供类型成员查询的类型落基类默认 `UndefinedProperty`。
- **⑤ 算子与调用派发**：VM 侧按**编译期选定的钩子名**（`runtime/str_table.hpp` 注册表拼写）经**魔术咨询口** `load_field_from_class` 取实现（实例 fields 遮蔽出局），取到后按调用形态调（调用区槽 0 保持 receiver）。二元算术、比较和位运算，以及一元取负与按位取反，均由 `load_operator_hook<Op>` 按操作码查接收者的类链。二元运算的接收者为左操作数。`call_value` 的 switch `default` 臂查 `__call__`，查询前把槽 0 设为实际被调用对象，再用**同一调用区**递归分发，实参槽位不变。显示咨询（`__str__`）住 `Eval::stringify`，重入见 runtime.md「显示渲染与外部调用」。咨询源同前：内置容器查自身 bootstrap 类链、类值走元类链（自身模板表结构性不可达）；miss 均落宿主咨询口的类措辞（`UndefinedProperty`；非对象 callee 仍报 `CallNonCallable`）。取实现恒走裸读零分配（与 `PREPARE_METHOD` 同形），绑定形态只属 `load_field_bound` 的值读取路径。
- 钩子名是**语言级事实**（拼写注册表 `runtime/str_table.hpp`）；方法仍在类表里（`"a".__add__("b")` 读路径不变）。
- **钩子自指/成环不兜底**：自指环经**类表条目**可达（实例 fields 已出局）--类上静态 `Box.__call__ = <实例>` 一类条目让咨询取到会再触发的值，无穷重 `call_value` 直至 C++ 栈溢出（SIGSEGV，无错误消息；`__str__` 自渲染不同，经重入口计数受嵌套深度上限折断报 `StackOverflow`）。按「手写死循环同类」处理、后果由使用者承担--不加自指检测、不改查找路径。

### 内置类型的成员面

- **无独立命名空间的内建对象共享类型成员查询与绑定**（权威说明，各子类头不复述）：裸读、绑定读与咨询口同起自自身 bootstrap 类链（`ctx.string_class()` / `ctx.list_class()` / ...）沿链查表，miss 的类措辞 fail 随协议透传；`load_field_from_class` 直取类链原生值；`load_field` 继承基类默认委托咨询口（无 fields）；`load_field_bound` 继承基类默认实现，仅对 `ObjFunction::is_method()` 为真的函数创建绑定方法，普通值、普通/静态函数和已有 BoundMethod 原样返回；函数族（function/boundmethod）与协程值也继承该默认绑定策略；读取绑定方法对象自身的类型方法时以该对象为接收者。Coroutine 静态原语不绑定。跨类方法赋值不改变归属，但**没有统一的接收者归属校验**：只有原生方法在 `NativeCallInfo::receiver<T>()` 处按 `obj_tag` 报 `TypeMismatch`；aria 方法（`call_bound_method` / `call_aria_fn`）只查元数，拿错 `this` 会跑到字段读失败才报 `UndefinedProperty`。
- 内置类型的 `store_field` 不 override（基类默认即正确行为--不可变成员面）。
- 方法面构造口 = 各宿主类公有静态 `XxxClass::make_class`（建类挂 super 并经 `Builtin::register_class_methods` 底座装载方法面，`ObjectClass` 根类免 super），Coroutine 的静态原语经 `register_class_functions` 注册，不设置定义类。方法表住各 `XxxClass.cpp` 的匿名命名空间（Coroutine 的四原语例外，住宿主类头内的 `static constexpr`）；`Function`/`BoundMethod`/`Module`/`Class` 四类没有方法表。全局面编排口 = `Builtin::register_builtins`（住 `runtime/builtins/Builtin.{hpp,cpp}`）。
- `ObjStream` 借用已打开的 `FILE*`，从 `ctx.stream_class()` 查找成员。对象按 `Access` 校验读写。双向句柄须已定位、按二进制更新模式打开且由此对象独占 I/O。写转读先刷新，读转写用 `fgetpos` / `fsetpos` 同步当前游标。
- FunctionClass / BoundMethodClass / ModuleClass / ClassClass 不定义自身方法表，只提供类链归属与默认显示。
  CoroutineClass 定义静态原语。`runtime/value_register.hpp` 类段注册所有 bootstrap 类，数量由表派生。
  `Stream` 类由 VM 内部持有，脚本通过 `std:io` 取得标准流实例。

## 跨类型规则

### 工厂守卫

- **工厂守卫原则**（全部 `new_<type>` 工厂通用，各工厂头注释不复述）：**每方只守自己创建的**。
- 工厂不替调用方守卫**入参**（入参非本工厂创建；`name` 经 intern 是 weak root，`klass`/`module`/`super` 可能尚未入任何根）；工厂内部新建的对象（便捷重载内 intern 的串）自带 `make_guard` 自守。
- 故调用方须在调用前自行根化自己传入的对象入参；工厂返回对象白色无根、建成即须发布进根（写回值栈槽 / 链入 VM 开链）。

### `defining_class_` 戳规则

- 闭包上的 `defining_class_` **一职双任**：super 来源（`LOAD_SUPER_FIELD` 从 `frame.function->defining_class()` 直读）+ **方法性标记**（`is_method()`；读路径 `ObjInstance::load_field_bound` / `LOAD_SUPER_FIELD` 据非空判绑 this）。
- **判别按戳不按值类型**：MAKE_METHOD 注册时戳、MAKE_STATIC / 类上赋值不戳 ⟹ 静态槽原值直读；赋值闭包无戳 ⟹ 改写后按静态读原值、不再绑定（方法性随值携带）。
- **挂闭包而非共享的 `ObjFnProto` 常量**：函数体内 def 执行 N 次产生 N 个类共用同一原型常量，superclass 运行期可重绑，戳共享原型会跨实例串错 super 链。
- 非方法闭包（静态方法 fun / lambda / 其余）恒 nullptr。
- 原生函数沿用同一 `defining_class_` 判据：`register_class_methods` 设置注册类，`new_function` 默认与 `register_class_functions` 保持 nullptr。成员赋值不重写归属，trace 标记定义类；不设通用接收者归属校验。
- 自动绑定统一经 `try_as_method` 取出带实例方法标记的函数；普通函数或已有 BoundMethod 原样返回。`super` 读取也用此判据。显式构造 BoundMethod 只要求函数指针非空。

### 构造器查询

- `init` 是类成员表中的普通 `Value`，可保存脚本函数、原生函数或其他值。类不单独缓存构造器。
- `Eval::call_class` 在实参求值完成、新实例入槽保活后，经 `ObjClass::find_field` 从被调用类沿当前父链查询 `init`，再以实例为槽 0 接收者交 `call_value` 分派。Object 根类预置该成员，完整类链须命中，缺失由 ASSERT 检查内部不变量。查询不绑定方法、不回退 Class 元类。
- 子类未覆盖时，父类改写 `init` 对下一次实例化生效；子类自身的 `init` 遮蔽父类，命中 nil 或其他非可调用值也不回退，调用时由 `call_value` 报 CallNonCallable。Object 根类的默认原生 `init` 经 bootstrap 写入成员表。
- `set_field` 是类成员**创建路径的唯一公开写入口**（MAKE_STATIC / MAKE_METHOD 注册、bootstrap 注册与 `store_field` 共用），只写接收类自身表；继承查询经 `find_field` 沿当前父链读取。

继承缓存的失效约束见[类对象笔记](../notes/object/objclass.md)。

### 类成员读写与绑定方法不缓存

- **类成员读写取 Python/JS 式读穿透、写遮蔽**：读沿 super 链 fall-through；写落**接收类自身**表（继承名新建遮蔽键、本类已有原槽更新、沿链全 miss 的新名字亦落接收类，动态新增允许），父表不动。
- **绑定方法不缓存**：`ObjInstance::load_field_bound` 先查实例字段，命中原样返回（包括裸方法、已有绑定方法与 nil）；仅类链命中的脚本/原生实例方法**每次访问现场绑定**新 `ObjBoundMethod`，**不写回 fields**。
- 缓存会让「类 / 父类改写方法」对已取过方法的实例陈旧、monkey patch 半可用且难解释；不缓存换来改写对既有实例立即生效（monkey patch 完整）与 `fields_` 回归纯字段。
- 方法值是一等值省不掉；**调用路径**（`PREPARE_METHOD` 与算子/调用派发）经裸查找 `load_field` 走零分配、不绑定形态。

### 迭代器族契约

- `ObjIterator` 是**唯一非 final 的 Object 子类型**（引擎缝基类，每源小子类继承；其余子类型全 final。`ObjType::ITERATOR`，语言层单数类型名 `type(it)` 恒 `"Iterator"`）。
- 基类钉纯虚契约：`has_next() const noexcept -> bool`（纯查询、无分配无 fail，故不收 ctx）、`next(AriaExeContext&) -> Opt<Value>`（取下一元素并推进；越界一行 `return ctx.fail(IterationExhausted)`）、`trace`（各子类标各自的源，纯虚钉住忘标 = 编译错）、`size()`。
- `load_field_from_class` 在迭代器基类重写一次、全子类共享（走 Iterator bootstrap 类表）；`load_field` / `load_field_bound` 继承 Object 的默认查询与绑定；`repr` 渲染 `<iterator>`；`equals` 默认地址判等。
- 每源一个小子类、各持自然游标；**range 迭代器是唯一无源对象者**（range 不可变，ctor 期把端点拷成标量自足，`trace` 空体；方向构造期定向，from > to 即倒序）。
- range 游标用 i64 容纳 i48 域外一位：有界区间合法终点产出后正常耗尽；无上界区间 `has_next` 恒真，产出 `kIntMax` 后再次 `next` 才经 `ctx.fail(IntegerOverflow, "integer result out of range")` 报错，不回绕、不提前拒绝合法终点。
- map 迭代序 unspecified（非定序哈希表），map 迭代器产出 `[k, v]` 二元 list。迭代器只持源 Map 与数字扫描位置，不检测源 Map 的修改。遍历中增删键或清空后，不保证结果完整、去重、产出数量或正常完成；覆写已有值允许继续遍历，后续读取看到新值。
- Map 的 `has_next` 与 `next` 每次经 [HashTable](memory.md#memoryhashtablehpp) 的 `scan_from` 扫描当前有效条目，不跨调用保留槽位引用；无条目时 `has_next` 返回 false，`next` 报 `IterationExhausted`。条目副本中的键值经源 Map 保持 GC 可达，扫描与产出之间不调用用户代码。修改后的遍历仍须保证读取安全，原因见[迭代器笔记](../notes/object/iterator.md)。
- List 迭代器按当前长度和下标动态读取，插入或删除可能造成重复或跳过，追加可以延长遍历。String 与 Range 的源内容不可变。
- **协议三方法（`iter`/`has_next`/`next`）是类表方法，不为迭代协议另开 Object 虚函数**：① 方法必须一等（`var n = it.next; n()` 虚函数做不了）；② 与用户类统一，单一派发路径；③ VM 内部无迭代消费者（解构走下标、GC 不迭代），双通道纯漂移风险；④ 能实现 `iter` 的对象必已支持成员查找、必已有方法表。
- **形态判据 = 每源子类 + 纯虚契约**：单一 `ObjIterator{source, cursor}` 兼多义、按类型 `switch` 分派，违背引擎缝「不按子类型分型」。游标必须随迭代器走--容器自带游标会让嵌套遍历同一容器互相串扰。
- 语言方法面（has_next/next）住 `runtime/builtins/IteratorClass`。

### 模块身份

- 文件模块的 `name_`、`dir_` 来自 `fs::module_name_and_dir` 给出的 stem 和 dirname。原生标准库模块的
  `name_` 是完整逻辑名（如 `std:math`），`dir_` 是空串。两者都是非空的驻留字符串指针。
- `abs_path()` 即时合成：`dir_` 内容空 -> 返空串（无目录锚点）；`name_` 内容空 -> 仅返 `dir_`；否则拼接（供 IMPORT 相对导入取 dirname 作基）。
- `format_location(line)` = 未捕获堆栈跟踪 at 行用的位置串（`"<loc>:<line>"`）：文件模块取 `abs_path()`；合成模块（`name_` 以 `<` 开头--`aria.hpp` 约定尖括号名标记 VM 合成实体，其 `abs_path()` 会拼出伪路径）与无目录锚点（`abs_path()` 空）退化为 `name_`。纯 `std::format` 拼接、不分配 GC 对象（`unwind` 物化路径依赖「无 GC 分配点」）。
- 加载与模块表键的契约见 [导入规格](specs/import.md#模块表键)。
- 成员协议：文件模块用顶层绑定填充 `globals_`，原生模块由注册函数填充。`load_field` 直读该表，
  函数读取不绑定 this，nil 值绑定与 miss 由 find 空态区分。`store_field` 始终拒绝写入。

### 切片段两类型共享

- `ObjRange::resolve_slice_bounds(size) const noexcept`（`ObjRange.cpp` 收口）是 `ObjList` 与 `ObjString` 切片的共同解析口，返 `Opt<SliceSegment>{start, count, is_reversed}`。
- 长度与方向的折算全在解析口：有上界形态两端点各从尾计数、方向由归一化端点大小关系自带（与 range 迭代同一判据）、不含上界少走迭代序末元素、**`a...a` 是空段而 `a..a` 产单元素**（`count = |from - to| + (含上界 ? 1 : 0)`）；**无上界形态 `i..` 走后缀语义**，起点从尾计数后允许 `== size` 得空段（解构 rest 的空尾据此成立）。
- 端点越界与空容器同为 nullopt，唯一失败文案 `slice range {} out of range`（插被请求的 range 渲染，list 与 string 同串）。
- list 切片铸新 list 段拷（正序整段一次拷 / 倒序经 `Array::copy_reversed_from`）；string 切片域仍是字节，倒序段产出字节倒排串（多字节输入下非合法 UTF-8）。

### GC / 根纪律

- 协议内可分配（fail 装箱 `new_exception`、`new_bound_method`），调用方保证接收者「栈即根」（peek 不弹）。
- 工厂返回的白色无根对象须发布进根--写回原槽（`run_load_field` / `run_load_index`）或链入 VM 开链（upvalue，链上节点经宿主 `ObjMovement` 的 trace 保命）。
- `Object::equals` 契约须 **GC-pure**（EQUAL 在 off-stack 裸局部上比较，触发 collect 会回收操作数）。
- 递归比较 / 渲染子值的容器入口须挂 `EqualGuard` / `PrintGuard` 防环（重遇同对视为相等 / 截断：list 渲染 `[...]`、map 渲染 `{...}`）。
- **真 GC 点只有 `new_object` 顶部的 `maybe_collect`**（另加 VM safe point）：`allocate`/`reallocate`、`HashTable::set`、驻留池落表都不触发 GC--这是「发布后免守卫」的全部依据；反向错误（裸持白色对象跨真 GC 点却漏 `make_guard`）由 stress GC 测试守。
- `module_` 回指与 `module->entry_` 成环，mark-sweep 三色标记破环。

### 类型判断 / 转换约定（强制）

- 纯谓词（断言 / fail-fast / 不需要指针）用 `obj->is<T>()`。
- 「守卫后使用」成对场景优先一步 `obj->try_as<T>()`（类型只写一次，DEBUG 单次 dynamic_cast 优于成对的两次）。
- `switch (obj->type())` 臂内等静态已知场合用 `obj->as<T>()`（NDEBUG 裸 cast 不校验）；多分支枚举分派（如 `Eval::call_value`）天然合理，保留枚举写法。
- **禁写 `obj->type() == ObjType::X` + `static_cast<X*>(obj)`**--三件套自文档化且 DEBUG 享 dynamic_cast 校验。三件套是 Object 的成员模板，子类型禁定义同名成员（成员调用从派生类作用域起查找，同名即遮蔽）。
- 从 `Value` 出发的「守卫后使用」用 `value/ObjBridge.hpp` 的 `try_as_obj<T>(v)` 一步收口（非对象 / 类型不符返 nullptr）；分步场合仍先 `v.is_obj()` 再 `v.as_obj()->is/as<X>()`。
- `obj_tag<T>()`（`Object.hpp`）是 tag↔类 的第二张表，`NativeCallInfo::receiver<T>()` 靠它按 tag 收窄；新增需要 `receiver<T>()` 的类型必须同批扩它，否则命中 `STATIC_UNREACHABLE`（编译期炸）。
- 迭代器共享 `ObjType::ITERATOR`，`is<T>()` 只支持按族基类 ObjIterator 查询，不能据此区分具体迭代器子类。
- 新增独立对象类型时，同步 `ObjType`、`to_string(ObjType)`、`obj_tag<T>()` 和指令画像的类型上界检查。
  若该类型能作为语言值出现，还要同步 `runtime/builtins/Builtin.cpp` 的 `class_of`，供 `is_a` 查询。

## 成员访问分离

module 的普通 `load_field` 只查 `globals_`，class 只查本类及父类模板表，miss 就地 fail，不回退到 Module/Class 类链；隐式钩子仍走 `load_field_from_class`，模块 globals 与类自身模板表不参与其对象身份的隐式查询。`is_a`/`is_subclass` 是全局函数，走 `Builtin.cpp` 内部的纯结构查询；Object 类上已无内建 `is_a`。

原生实例方法以 `defining_class_` 标记，绑定读取与脚本方法共用 `is_method`；方法调用恒带显式接收者（槽 0），不存在未绑定方法的显式首参调用形态，`PREPARE_METHOD`/`CALL_METHOD` 的栈形固定。
