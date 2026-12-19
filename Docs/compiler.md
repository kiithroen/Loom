# 컴파일러

`.loom` 원문을 `Module`(바이트코드)로 바꾸는 렉서·파서·컴파일러의 구현 규칙이다. 언어의 겉 의미는 [`language.md`](language.md), 실행은 [`vm.md`](vm.md), 호스트 바인딩은 [`host.md`](host.md) 가 맡는다.

코드: `Source/Loom/Lexer.cpp`, `Source/Loom/Parser.cpp`, `Source/Loom/Ast.h`, `Source/Loom/Compiler*.cpp`, `Source/Loom/CompilerDetail.h`, `Include/Loom/Compiler.h`, `Include/Loom/Proto.h`
테스트: `Tests/Lexer/`, `Tests/Parser/`, `Tests/Compiler/`(골든, `Tests/GoldenTests.cpp`), `Tests/CoreApiTests.cpp`(`Api/multi_file`, 선언 순서·레이어·private 표시 이름). 수식어는 `Tests/Parser/modifiers.loom`·`private_namespace.loom`, 상속 검사는 `Tests/Compiler/inherit*.loom`·`override_errors.loom`·`private_member_errors.loom`

## 파이프라인

```
원문 ─Lex→ Token[] ─Parser→ AST ─CompileProgramWithFiles→ Module ─SerializeModule→ 바이트코드
```

- 진입점은 `CompileSource`(원문 하나)와 `CompileUnits`(여러 파일)다. `CompileUnits` 는 모든 파일의 파싱 오류를 파일 순서대로 모으고, 하나라도 있으면 컴파일하지 않는다. 없으면 맨 바깥 문장을 파일 순서대로 이어 붙여 한 프로그램(main 하나)으로 컴파일한다. 파일마다 `SourceUnit::layer`(0 기본, 1 이상 모드 레이어)를 `ModuleContext::fileLayers` 에 둔다
- 명령마다 만든 토큰의 줄·열·파일(`Token::file`)을 `Proto::positions` 에 넣는다. 이항 연산은 연산자 토큰이라 런타임 오류가 연산자를 가리킨다
- 명령 목록과 형식은 `Include/Loom/Opcode.h` 의 `LOOM_OPCODES` 가 원본이다
- CLI(`Source/Cli/Main.cpp`): `loom tokens|ast|dis|run|ticks [--no-fold] <파일>...` 은 단계별 덤프·실행, `loom check` 는 검사만(`--mod` 로 모드 폴더를 얹는다), `loom build -o <출력>` 은 바이트코드를 쓴다

## 렉서

- `Lex` 는 원문을 미리 다 잘라 `Eof` 로 끝나는 배열을 돌려준다. `Token::text` 는 원문을 가리키는 `string_view` 라 **원문이 토큰·AST 보다 오래 살아야 한다.** 종류는 X-매크로 `LOOM_TOKEN_KINDS` 한 곳에서 `TokenKind`·`TokenKindName` 을 함께 만든다
- 첫 글자로 갈래를 정하고 최장 일치로 먹는다(`a+++b` 는 `a ++ + b`). 키워드는 이름을 끝까지 읽은 뒤 `kKeywords` 에서 찾는다. 점 뒤에 숫자가 와야 실수다(`1.x` 는 멤버 접근)
- 이스케이프(`\n` `\t` `\"` `\\`)는 **검사만 하고 풀지 않는다.** 풀기·정수 범위·틱 변환은 뒤 단계 몫이다. 열은 UTF-8 글자 단위이고 파일 앞 BOM 은 건너뛴다
- 오류에서 멈추지 않고 `Error` 토큰(`text` 가 메시지)을 넣고 이어 간다. 닫히지 않은 문자열은 줄 끝, 주석은 파일 끝까지 먹어 뒤 토큰이 꼬이지 않게 한다

## 파서

AST 노드(`Expr`·`Stmt`)는 모두 `token` 을 들어 뒤 단계 오류가 줄·열을 안다.

**식은 Pratt 파서다.** `ParseExpr(minPrecedence)` 가 전위(`ParsePrefix`) 하나를 읽고, 다음 연산자의 결합력(`InfixPrecedence`)이 `minPrecedence` 보다 큰 동안 `ParseInfix` 로 왼쪽 식을 키운다. 결합력은 약한 순으로 `kTernary`(`?:`, 오른쪽 결합) < `kOr` < `kAnd` < `kEquality` < `kComparison` < `kTerm` < `kFactor` < `kUnary`(전위 `! -`) < `kPostfix`(`()` `.` `[]`)다.

- 왼쪽 결합은 오른쪽을 `ParseExpr(precedence)`, 오른쪽 결합은 `ParseExpr(precedence - 1)` 로 읽는다. 괄호 안과 삼항 가운데는 `ParseExpr(kNone)` 이다
- `ParseLiteral` 이 렉서가 미룬 해석을 한다. `wait` 나 틱 수 뒤에 `until` 이 오면 `ExprKind::Wait` 식이다

**문장은 재귀 하강이다.** `ParseStatement` 가 첫 토큰으로 갈래를 정한다. 식으로 시작하면 식을 다 읽은 뒤 뒤를 보고(`ParseSimpleStatement`) `Assign`·`Increment`·식 문장을 가른다. 대입·증감은 식이 아니라 문장이고, 대상 검사(`RequireAssignable`)는 이름만 받는다. 함수·`script`·`enum`·`record` 는 맨 바깥에만 온다(`TopLevelStatement` 가 켠 `atTopLevel_` 을 `ParseStatement` 가 들어가자마자 끈다).

**오류 복구는 공황 모드다.** 실패하면 `failed_` 를 세우고 `Recover` 까지 빠져나가 `Synchronize` 로 문장 경계까지 버린다. 그래서 오류는 문장마다 많아야 하나다.

- 경계는 `;` 를 먹은 뒤, 문장을 여는 키워드 **앞**(빠뜨린 `;` 뒤의 선언이 살아남는다), `}` **앞**(블록을 닫는 `}` 를 삼키지 않는다)이다. 버리다 만난 `{ … }` 는 짝을 맞춰 통째로 버린다. 복구가 제자리에 멈추면 토큰 하나를 버려 맴돌지 않는다
- 문장·식이 겹친 깊이가 `Parser::kMaxParseDepth` 를 넘으면 멈춘다. AST 를 재귀로 도는 뒤 단계의 C++ 스택을 지킨다

**수식어(`public`·`private`·`override`)는 선언 앞에서 모아 읽는다.** 맨 바깥 선언은 `ParseVisibility` 가, 스크립트 멤버는 `ParseScript` 의 멤버 고리가 읽어 `Stmt::isPrivate`·`isOverride` 로 남긴다. `isPrivate` 는 적은 낱말이 아니라 뜻이다. 맨 바깥 선언은 `private` 를 적었을 때, 스크립트 멤버(필드·함수·상수·시그널)는 `public`·`override` 를 적지 않았을 때 참이다. 수식어를 잘못 쓴 자리(중복, `override` 와 공개 범위 함께, 붙일 수 없는 선언)는 오류 하나를 내고 그 낱말만 건너뛰어 선언은 그대로 읽는다(`SkipMisplacedModifier`). AST 덤프는 스크립트 멤버에 `public`, 맨 바깥 선언에 `private`, 바꾸는 선언에 `override` 만 찍는다

## 모듈 컴파일 순서

`CompileProgramWithFiles` 는 선언을 모두 모은 뒤 코드를 낸다. 그래서 선언보다 앞에서 부르거나 서로 부를 수 있다.

1. 파일마다 `namespace` 선언을 모은다(`fileNamespaces`)
2. 호스트 enum, 내장 상수 `TickRate`, 전역 `enum` 전부, 그다음 `record`, 함수 시그니처(`FunctionInfo`), 전역 상수·상수 배열을 모은다. 이름 중복(`IsBuiltinName`, 호스트 함수·enum 포함)은 여기서 잡는다
3. 스크립트를 모은다(`CollectScript`, 상속은 `MergeScript`). 스크립트 함수도 `FunctionInfo` 에 들어간다
4. `InferEffects` 로 함수마다 멈출 수 있는지·`go` 할 수 있는지 정한다
5. main, 함수, 핸들러(`CompileScripts`)를 컴파일한다. 함수마다 `Compiler` 를 새로 만든다
6. 진단을 파일 → 줄 → 열로 정렬하고 같은 자리·같은 메시지는 하나만 남긴다(상속한 핸들러는 자손마다 다시 컴파일된다). 진단이 있으면 `Module` 을 내지 않는다

**선언 수집 순서**는 (레이어 오름차순, 파일 순서)다(`orderedStmts`). 기본 파일과 모드 파일의 이름이 겹치면 파일 이름 순서와 상관없이 모드 쪽 선언이 중복 오류(먼저 정의한 기본 파일과 줄)를 받는다. 모드가 같은 경로로 바꾼 기본 파일도 모드 레이어라 뒤로 간다. 그래서 아래 단계는 수집 순서에 기대지 않는다.

- record 필드 타입은 모을 때 바로 풀므로 enum 을 모두 모은 뒤 record 를 모은다
- 전역 상수는 선언 순서와 상관없이 서로 참조한다. 모은 뒤 `evalEntry` 가 식이 참조하는 상수(`findConstEntry`, 이름 찾기와 같은 순서)를 먼저 평가한다(깊이 우선). 평가 중인 상수를 다시 만나면 "상수 정의가 순환한다" 오류 하나를 내고 그 상수는 자리만 채운다
- 이름: 네임스페이스 선언은 `Ns.이름`, private 선언은 `__private#<파일 번호>#이름`(`MakeSymbolName`, `kPrivateSymbolPrefix`)이 모듈 안 이름이라 파일끼리 겹치지 않는다. private 스크립트 멤버는 `__private#<선언한 스크립트>#이름`(`PrivateMemberName`)이다. 선언한 스크립트는 표시 이름(네임스페이스 공용 스크립트는 `Ns.이름`)이라 파일 순서가 바뀌어도 같다. 진단·호출 스택·인스펙터 스냅샷(`TrackSnapshot::function`)에 보일 때는 `DisplaySymbolName` 으로 접두사를 빼고, 시그널 하나(`TrackSnapshot::waitSignal`, `TraceHooks::onEmit`)는 `MemberDisplayName` 으로 뺀다(`Include/Loom/Proto.h`). 역어셈블은 내부 이름 그대로다

**함수 번호**는 main 0, `FunctionInfo` 순서 1..F, 그 뒤가 트랙 블록·핸들러·watch 조건·defer 본문을 만든 순서다(`ModuleContext::AddProto`). 함수는 값이 아니라 모든 호출 대상이 컴파일 타임에 정해진다.

## 레지스터

레지스터는 스택처럼 준다(`freeRegister_`). 아래층은 지역 변수(블록 끝까지 산다), 위층은 임시값(다 쓰면 `Release(mark)`)이다.

- **문장과 문장 사이에는 임시값이 없다.** `Statement` 끝에서 `freeRegister_ == locals_.size()` 를 `LOOM_ASSERT` 로 본다. 컴파일 오류는 `Fail` 이 `failed_` 를 세워 문장마다 첫 것만 남기고, 그 문장을 버려 지역 변수 높이로 되돌린 뒤 다음 문장으로 간다
- 블록이 끝나면 그 자리를 다음 선언이 다시 쓴다. 점프로 블록을 빠져나가도 런타임에 할 일이 없다. `maxRegisters` 가 `kMaxRegisters` 를 넘으면 오류다
- `Operand(e)` 는 지역 변수 이름이면 명령 없이 그 레지스터를, 아니면 새 임시에 계산한 레지스터를 준다. 필드·속성은 지역 변수가 아니다(`IsLocalName`)
- `CompileInto(e, target)` 는 `target` 이 이름 없는 임시(`IsTemporary`)면 첫 피연산자를 거기 바로 계산한다(`FirstOperand`). **지역 변수 자리에는 마지막 명령 하나만 쓴다.** `x = 1 + x;` 에서 `1` 을 먼저 `x` 에 쓰면 오른쪽 `x` 가 망가진다. 선언 중인 변수는 이름이 아직 안 보여 임시로 친다

## 타입과 명령 선택

모든 식의 타입이 컴파일 타임에 정해지고 VM 은 타입을 검사하지 않는다.

- `CompileInto` 는 맨 먼저 `TypeOf` 를 불러 모든 식이 검사를 거치게 한다. 결과는 `types_` 에 기억해 깊은 식에서 다시 계산하지 않는다
- `SelectBinary` 가 명령과 각 쪽을 넣을 타입을 고른다. 정수끼리면 `…I`, 실수가 끼면 `…F` 이고 int 쪽을 바꾼다(정수 상수는 실수 상수로, 그 밖은 `TOFLOAT`). 문자열 `+` 는 `CONCAT`, 벡터류는 `…V` 계열이고 `EQ`·`NE` 는 바꾸지 않는다. `a > b` 는 B·C 자리만 바꾼 `LTI`·`LTF` 이고 계산 순서는 그대로 왼쪽 먼저다
- 넣기(초기화·대입, 인자, 반환값, 삼항의 갈래)는 `CompileAs` 가 `Assignable` 규칙으로 한다. 바뀌는 것은 임시라 넘긴 변수는 그대로다

## 상수 접기

`ConstantValue(e)` 가 상수 식이면 값을 돌려주고 `CompileInto` 는 값 하나만 싣는다.

- 상수 식은 리터럴, 상수·enum·상수 배열 이름(표 번호), 피연산자가 모두 상수인 단항·이항이다. `&&`·`||` 와 변수는 접지 않는다(상수 전파 없음)
- **VM 과 같은 계산을 쓴다.** `SelectBinary` 로 같은 명령을 고르고 `ConvertConstant` 로 같은 쪽을 바꾼 뒤 `Operations.cpp` 의 `EvaluateBinary` 로 계산한다. 정수 넘침·나눗셈 자르기·나머지 부호가 저절로 같다. 반드시 실패하는 상수 식(`1 / 0`)은 VM 과 같은 메시지·자리의 컴파일 오류다
- 결합 순서를 바꾸지 않는다(`x * 2 * 3` 은 접지 않는다). 실수는 결합 법칙이 없고 정수도 넘침이 섞이면 달라진다
- `CompileOptions::foldConstants` 를 끄면(`--no-fold`) 상수 식도 명령으로 낸다. 필드 초기값·`case` 값은 그래도 접는다(`forceFold_`). 골든 `Vm` 묶음이 접기를 끄고 켜고 두 번 돌려 같은 기대 파일과 견주므로 접은 값과 실행 값이 글자까지 같아야 한다
- 상수 표는 같은 상수를 한 번만 넣는다(`SameConstant`). 종류가 다르면 다른 상수이고 실수 성분은 비트로 견준다(`0.0` 과 `-0.0`). 문자열 상수는 `StringPool::Intern` 으로 영구 등록한다
- `CompileOptions::exportPrivateConstants` 면 private 상수·상수 배열(맨 바깥은 `Module::constants`, 스크립트 멤버는 `ScriptInfo::constants`)도 내부 이름으로 남긴다(언어 서버 hover 의 값). 기본은 공용 상수만 남긴다
- 초 리터럴은 `round(초 × CompileOptions::tickRate)` 틱 정수이고 리터럴마다 따로 반올림한다. `Seconds(ticks)` 는 `IsSecondsCall` 로 호출 자리에서 직접 처리한다

## 점프와 제어문

거리는 점프 **다음** 명령부터 잰 부호 있는 16비트(`sBx`)이고 넘으면 컴파일 오류다.

- 앞으로 뛰는 점프는 거리 0 으로 내고(`EmitJump`) 도착지를 다 낸 뒤 채운다(`PatchJump`). 뒤로 뛰는 점프는 바로 채운다(`EmitJumpBack`)
- `JumpIfFalse` 가 조건을 계산해 `JMPF` 를 낸다. 조건은 bool 이어야 하고, 상수 조건은 검사 명령을 내지 않는다(`while (true)` 는 점프 없이 돈다)
- 제어문 몸통은 블록이 아니어도 제 스코프를 갖는다(`ScopedStatement`)
- `loops_` 에 고리마다 `break`·`continue` 점프를 모았다가 `FinishLoop` 가 채운다. `switch` 도 `loops_` 에 들어가 `break` 의 대상이 되고 `continue` 는 건너뛴다. `switch` 는 `case` 상수마다 `EQ`·`JMPT` 를 낸다
- `a && b` 는 `target = a; JMPF target → 끝; target = b` 다(`||` 는 `JMPT`). `target` 에 두 번 쓰므로 **지역 변수 자리면 임시에 계산한 뒤 `MOVE`** 한다. 삼항은 갈래마다 마지막에 한 번만 쓰므로 지역 변수 자리에도 바로 쓴다

## 호출

- `EmitCall` 이 인자를 `base`, `base+1`, … 에 왼쪽부터 계산하고 `CALL base f` 를 낸다. 결과는 `base` 에 남는다. VM 이 `base` 를 불린 함수의 `r0` 으로 삼으므로 인자를 옮기는 명령이 없다([`vm.md`](vm.md) "호출 규약")
- `base` 는 결과 자리가 맨 위 임시면 그 자리다. 이미 있는 지역 변수면 맨 위에 새로 잡고 `MOVE` 한다. 그 위에 살아 있는 지역 변수를 불린 함수의 창이 덮을 수 있기 때문이다
- 호스트 함수는 고정 인자면 `CALLHOST base h`, 가변 인자면 `CALLHOSTV base h` 와 다음 워드의 인자 수다. 인자 타입은 부르는 쪽이 맞추고 불린 쪽은 다시 보지 않는다
- 호스트 함수의 인자·반환 타입은 `HostParamType`·`HostReturnType` 이 정한다. enum 타입을 적은 자리(`HostFunction::paramEnums`·`returnEnum`, [`host.md`](host.md))는 그 호스트 enum 의 `Type` 이고 나머지는 `FromHostType` 이다. 호스트 enum 은 `ModuleContext::enums` 맨 앞에 `Host::Enums()` 순서로 들어가므로 호스트의 enum 번호가 곧 `Type::index` 다. 명령은 `int` 인자·반환과 같다
- `void` 가 아닌 함수는 `AlwaysReturns` 가 구조만 보고 끝까지 지나가는 길이 없는지 판정한다. 몸통 끝에는 늘 `LOADNIL`·`RETURN` 을 붙인다

## 트랙 블록·watch·defer

셋 다 블록을 따로 된 `Proto` 로 컴파일하고, 지금 보이는 지역 변수 `n` 개를 같은 번호의 레지스터로 넘긴다. 받은 변수는 읽기 전용(`readOnly`)이라 복사본이 곧 같은 변수다. 바깥 지역 상수는 `ShareConsts` 로 넘긴다. 이름은 키워드 자리 `줄:열` 이다.

| 문장 | 명령 | `ProtoKind` | 막는 것 |
|---|---|---|---|
| `track { … }` | `TRACK n f`. 뒤에 다른 문장이 처음 올 때와 문장 목록 끝에 `JOIN` | `Track` | 바깥 변수 쓰기, `return 값`. main·핸들러에서만(`allowTrack_`) |
| `watch (c) { … } else …` | `WATCH n f`, 끊겼을 때 갈 곳의 `JMP`, 몸통, `UNWATCH`, (`else` 가 있으면) `JMP 끝` 과 `else` | `Condition` | 멈춤·`go`(`noSuspend_`·`noGo_`) |
| `defer 문장;` | `DEFER n f`. 문장 목록 끝에 늘어난 수만큼 `UNDEFER k` | `Defer` | 멈춤·`go`·`return`(`noReturn_`)·`track`·바깥 변수 쓰기 |

- 조건과 defer 본문이 따로 된 함수인 까닭: 몸통이 다른 함수 안에서 멈춰 있을 때도 돈다. 그때 건 함수의 창 위에는 불린 함수의 창이 겹쳐 있어 건 함수의 임시 자리를 쓰면 그 창이 망가진다
- `break`·`continue` 는 빠져나가는 만큼 푼다(`EmitLeave`). 고리를 열 때의 `Loop::watchDepth`·`deferDepth` 와의 차이를, watch 몸통마다 그 안의 defer 를 `UNDEFER` 한 뒤 `UNWATCH` 하는 순서로 낸다. 역직렬화 검증이 이 짝 순서를 요구한다. `return` 이 지나는 것은 VM 이 푼다
- 한 함수 안의 watch 몸통 중첩은 `kMaxWatchNesting` 단까지다. defer 는 블록의 문장 목록에 바로 있어야 하고(`inBlockList_`), 핸들러 본문의 defer 는 끝의 `JOIN` 뒤에 풀린다

## wait

- `wait e;` → `WAIT re`(int). `wait 시그널;` → `WAITS`(`WaitStatement` 가 이름을 먼저 시그널에서 찾는다)
- `wait [n] until c` 는 새 명령 없이 고리로 낸다(`CompileWaitUntil`): 조건이 참이면 `true` 로, 아니면 `[남은 <= 0 이면 false 로]` `WAIT 1`, `[남은 -= 1]`, 처음으로. 남은 틱은 임시에 복사해 줄이고, 임시는 멈춘 동안 값 스택에 남아 식 가운데서 멈춰도 된다. 조건은 멈출 수 없다(`NoSuspend`)

## 스크립트

- `MergeScript` 가 상속을 컴파일 타임에 펼친다. 뿌리 조상부터 층마다 멤버를 쌓고, `override` 선언은 앞 층의 같은 자리(`SameSlot`: 공용 필드·공용 함수·상태의 이름, 스크립트 바로 아래 `on`·`update`)에 들어가 번호 순서는 조상 것이다. 조상의 핸들러·함수는 자손마다 다시 컴파일해 `go`·필드·호출이 자손 것을 가리킨다. `ScriptInfo`·직렬화·VM 은 상속을 모른다
- `MergeScript` 가 층마다 조상 자리와 대조해 오류를 낸다. `override` 인데 앞 층에 자리가 없으면 오류이고(앞 층의 같은 이름 다른 종류 공용 멤버, 같은 이름 private 멤버, 편집 거리로 고른 비슷한 이름의 자리를 덧붙인다), 앞 층의 자리를 `override` 없이 다시 선언하거나 앞 층의 공용 멤버와 이름만 같은 멤버를 선언해도 오류다. 바꾸는 필드의 타입·함수의 시그니처가 다른 것도 여기서 낸다. 오류 뒤에는 `override` 없이 겹친 필드·함수·상수·시그널 선언은 버리고(조상의 것이 남는다), 상태·핸들러는 바꾼 것으로 쳐서 `initial`·`go` 가 뒤따라 어긋나지 않게 한다. 자리가 없는 `override` 는 새 멤버로 둔다(조상의 공용 멤버와 이름이 겹칠 때만 버린다). 같은 층 안의 중복은 `CollectScript` 가 낸다
- private 멤버(필드·함수·상수·상수 배열·시그널)는 자리가 아니라(`SameSlot`) 따로 쌓인다. `CollectScript` 는 내부 이름으로 등록하고(`ModuleContext::MemberSymbolName`), 같은 스크립트가 선언한 멤버끼리는 공개 범위와 상관없이 이름이 겹치면 중복 오류다
- 멤버 코드가 보는 private 멤버는 그 코드를 선언한 스크립트(`Compiler::memberOwner_`, `ModuleContext::memberOwners`)가 정한다. 핸들러는 담은 상태(스크립트 바로 아래 것은 자기)를, 함수는 `FunctionInfo::owner` 를, 필드 초기값·스크립트 상수는 그 멤버를 선언한 스크립트를 쓰고 트랙 블록·watch 조건·defer 본문은 건 코드의 것을 물려받는다(`ShareConsts`). 필드·상수·상수 배열·시그널은 `VisibleMemberIndex`, 함수는 `LookupFunction` 이 그 스크립트의 private 멤버를 먼저 찾고, 그 스크립트가 그 이름의 private 멤버를 어느 종류로도 두지 않았을 때만(`ScriptContext::privateMembers`, `DeclaresPrivateMember`) 공용 멤버를 찾는다. 종류마다 따로 찾으므로 이렇게 해야 자손이 선언한 다른 종류의 같은 이름 공용 멤버(조상 private 함수와 같은 이름의 필드 등)가 조상 코드에 끼어들지 않는다. 다른 스크립트의 private 멤버는 찾지 않는다
- 필드는 `GETF`·`SETF` 로 읽고 쓰고, 초기값은 `FieldInitial` 이 상수로 계산한다. 이름은 지역 변수 → 필드 → 호스트 속성 순서로 찾는다
- 핸들러는 `ProtoKind::Handler`, 이름은 `스크립트.상태.핸들러`(스크립트 바로 아래 것은 `스크립트.핸들러`)이고 본문은 main 처럼 `CompileBody` 로 낸다. on 핸들러 인자는 `r0..` 지역 변수다. `exit`·`update` 는 `noSuspend_`, `exit` 는 `noGo_` 를 켠다
- 이벤트 표(`ScriptInfo::events`)는 처음 나온 순서이고 같은 이벤트는 모든 상태에서 인자의 타입과 enum 타입(`EventInfo::paramEnums`, 핸들러를 선언한 파일에서 푼 모듈 안 이름)이 같아야 한다(`EventIndex`). 상태마다 이벤트별 핸들러 칸(`StateInfo::on`: 없으면 -1, `ignore` 면 `kIgnoredHandler`)을 두고, 스크립트 바로 아래 것은 `ScriptInfo::any` 다
- `const` 는 인라인하고, 맨 바깥·스크립트 상수는 호스트가 읽을 사본(`ConstantInfo`)도 남긴다

**효과 추론**: `update`·`exit` 에서 멈추는 것, `exit`·조건·defer 본문에서 `go` 하는 것은 함수를 거쳐도 막아야 한다. `InferEffects` 는 `CollectEffects` 가 모은 직접 효과(`wait` 문장, `wait … until`, 멈추는 호스트 함수, `go`)를 부르는 쪽으로 퍼뜨려 함수마다 `mayWait`·`mayGo` 를 정한다. 바뀌는 것이 없을 때까지 되풀이하고(고정점) 성질은 거짓에서 참으로만 바뀌어 재귀가 있어도 끝난다. 부른 함수 때문이면 `waitVia`·`goVia` 에 적어 오류가 `Deep → Sleep → wait` 처럼 까닭의 길을 보인다. 구조만 보는 보수적 분석이고(`if (false) wait 1;` 도 멈출 수 있다), 역직렬화 검증이 같은 규칙을 다시 본다. `Ns.함수()` 호출을 가려내려고 지역 이름(`shadowed`)을 따라가므로 스코프가 컴파일러와 같아야 한다: 블록·`for`·`switch`·`case` 섹션, 그리고 `if`·`while`·`for`·`watch` 몸통(`ScopedStatement`)이 끝나면 그 안에서 선언한 이름을 버린다.

## 표 참조

값은 `Module::arrays` 의 번호(int)이고 상수 배열 이름은 늘 상수다. 레코드 배열은 필드마다 나뉜 배열이라 표 참조로 처음 쓸 때 행 번호 int 배열을 더한다(`ModuleContext::ArrayRef`). `p[i]`·`p.Length` 는 `INDEX`·`LEN`(범위는 VM 이 본다), 상수 배열 이름에 바로 쓴 `이름[i]` 는 `LOADELEM`(레코드 배열이면 `CHECKBOUNDS`), `이름.Length` 는 상수다.
