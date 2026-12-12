# VS Code 1.104.0 — chat sidebar surfaces (thinking part, tool invocation, context usage)

Target: **VS Code 1.104.0**, tag `1.104.0`, commit `f220831ea2d946c0dcb0f3eaa480eb435a2c1260`.
All files read from the partial clone with `git -C refs/vscode show HEAD:<path>`; paths are relative to the VS Code repo root and line numbers are those of the blob at `HEAD`.

"Dark+" = `extensions/theme-defaults/themes/dark_plus.json` = `"include": "./dark_vs.json"` (dark_plus.json:4). The `colors` block lives in `dark_vs.json`, so any token not overridden there falls back to the `dark` variant of its `registerColor()` default.

Two facts drive everything: chat CSS is **variable-driven** (font sizes from `--vscode-chat-font-size-body-*`, set at runtime in chatWidget.ts:730-737; colours from `--vscode-*`), and the base chat font size is **13 px** (`chat.fontSize`, chatLayoutService.ts:15), giving xs 11 / s 12 / m 13 / l 14 / xl 16 / xxl 20 (chatLayoutService.ts:31-41).

---

## A. Collapsible "thinking / reasoning" content part

### A.1 1.104.0 does have a dedicated thinking part

`chatContentParts/chatThinkingContentPart.ts` (170 lines) declares `ChatThinkingContentPart extends ChatCollapsibleContentPart` (:28); the base `chatContentParts/chatCollapsibleContentPart.ts` (117 lines) supplies the header button, chevron and collapse state (:19). It is dispatched from `renderChatContentPart` (chatListRenderer.ts:1240-1241 → `renderThinkingPart`, :1515) and gated by `chat.agent.thinkingStyle` (chatListRenderer.ts:1110-1112) — so thinking is a *configured instance* of the generic collapsible.

**Naming warning.** It reuses the "used context" class names; there is no `.chat-collapsible-header`/`-body` family in 1.104:

| emitter | class |
| --- | --- |
| chatCollapsibleContentPart.ts:60 | `.chat-used-context` (root of every collapsible) |
| chatCollapsibleContentPart.ts:47 | `.chat-used-context-label` (header button host) |
| chatThinkingContentPart.ts:77 | `.chat-used-context-list.chat-thinking-collapsible` (body) |
| chatThinkingContentPart.ts:78, :143 | `.chat-thinking-item.markdown-content` (one run) |
| chatThinkingContentPart.ts:66 | `.chat-thinking-box` (added to root) |

Dead CSS (`git grep` over `src`): `.chat-used-context-list.chat-thinking-items` (chat.css:2655) is styled but nothing emits `chat-thinking-items` — the TS emits `chat-thinking-collapsible`, which has **no rule**; `.chat-thinking-text` (chat.css:2711) has **no producer**. Both are inert.

Emitted tree (root/label/button: chatCollapsibleContentPart.ts:47-61; body appended :81-83):

```
.chat-used-context                                  ← root, tabIndex 0
  ├─ .chat-used-context-label                       ← ButtonWithIcon host
  │    └─ .monaco-button.monaco-text-button.monaco-icon-button
  │         ├─ [icon element] codicon-chevron-right | codicon-chevron-down
  │         └─ .monaco-button-mdlabel              ← label text
  └─ .chat-used-context-list.chat-thinking-collapsible
       └─ .chat-thinking-item.markdown-content
```

`ButtonWithIcon` appends `_iconElement` **before** `_mdlabelElement` (button.ts:632-634) ⇒ **chevron sits LEFT of the label**. Root gets `tabIndex = 0` (chatThinkingContentPart.ts:67).

### A.2 Collapsed header row — exact CSS

```css
/* chat.css:1812-1816 */
.interactive-session .chat-used-context { display: flex; flex-direction: column; gap: 2px; }
/* chat.css:1807-1810 — collapse is one display:none */
.interactive-session .chat-used-context.chat-used-context-collapsed .chat-used-context-list { display: none; }
/* chat.css:1870-1879 */
.interactive-session .chat-used-context-label {
	font-size: var(--vscode-chat-font-size-body-s);
	font-family: var(--vscode-chat-font-family, inherit);
	color: var(--vscode-descriptionForeground);
	user-select: none;
}
/* chat.css:1886-1899, 1905-1907 */
.interactive-session .chat-used-context-label .monaco-button {
	width: fit-content; border: none; border-radius: 4px;
	gap: 4px; text-align: initial; justify-content: initial;
	display: inline-flex;                     /* unsets Button layout */
	padding: 2px 6px 2px 2px;
}
/* chat.css:1913-1917 / 1924-1927 */
.interactive-session .chat-used-context-label .monaco-button:hover {
	background-color: var(--vscode-list-hoverBackground); color: var(--vscode-foreground); }
.interactive-session .chat-used-context-label .monaco-text-button:focus-visible {
	outline: 1px solid var(--vscode-focusBorder); }
```

Default state is collapsed (`_isExpanded = observableValue<boolean>(this, false)`, chatCollapsibleContentPart.ts:27; the class is toggled at :71).

| metric | value | source |
| --- | --- | --- |
| row height | **22 px** = 18 px line-height + 2+2 padding | button.css:17 + chat.css:1906 (`inferred` sum) |
| padding | **2 px top/bottom/left, 6 px right** | chat.css:1906 |
| font size / colour | **12 px** (`body-s`) / `--vscode-descriptionForeground` | chat.css:1871, 1873 |
| hover / radius | `--vscode-list-hoverBackground` / 4 px | chat.css:1914, 1890 |
| focus ring | 1 px `--vscode-focusBorder`, `focus-visible` only | chat.css:1926 |
| chevron↔label / header↔body gap | 4 px / 2 px | chat.css:1891, 1815 |

No `font-weight` rule applies to this selector — weight is inherited.

### A.3 Chevron size and position

Base glyph is `font: normal normal normal 16px/1 codicon` (codicon.css:13), reduced here: `font-size: var(--vscode-chat-font-size-body-s)` (chat.css:1929-1932) ⇒ **12 px chevron, left of the label**, 4 px flex gap plus `.monaco-text-button .codicon { margin: 0 0.2em }` (button.css:34-37). Glyph is *swapped*, not rotated: `chevronDown` expanded, `chevronRight` collapsed (chatCollapsibleContentPart.ts:70); the icon element is an empty div carrying `codicon codicon-chevron-*` (button.ts:632).

### A.4 Expanded body — CSS, separator, background

```css
/* chat.css:1818-1836 */
.chat-used-context-list {
	border: 1px solid var(--vscode-chat-requestBorder);
	border-radius: 4px;
	margin-bottom: 8px;
}
.interactive-session .chat-used-context-list { padding: 4px 3px; }
```

**No 1 px separator between header and body.** Separation is the 4 px-radius box around the body plus the 2 px flex gap; the header is a transparent borderless button (chat.css:1889) and the body has no background of its own.

```css
/* chat.css:2660-2667, 2674-2709 — thinking box with its connector dot */
.interactive-session .interactive-response .value .chat-thinking-box {
	outline: none; position: relative;
	color: var(--vscode-descriptionForeground);
	.chat-used-context { margin: 0px; }
	.chat-thinking-item {
		padding: 6px 12px;
		position: relative;
		.progress-container { margin-bottom: 0px; padding-top: 0px; }
		&::before, &::after {
			position: absolute; content: ''; display: block;
			border-radius: 50%; pointer-events: none;
		}
		&::before {                       /* mask hiding the connector line */
			background: var(--vscode-sideBar-background);
			top: 8px; left: -10px; width: 13px; height: 16px; z-index: 2;
		}
		&::after {                        /* the dot */
			top: 12px; left: -7px; width: 7px; height: 7px;
			background: var(--vscode-chat-requestBorder); z-index: 3;
		}
	}
}
/* chat.css:2722-2724 — chat docked in an editor tab */
.editor-instance .chat-thinking-box .chat-thinking-item ::before { background: var(--vscode-editor-background); }
```

Body metrics: padding **4 px 3 px** (:1831), per-run padding **6 px 12 px** (:2675), border 1 px `chat.requestBorder` + radius 4 px (:1823-1824), margin-bottom 8 px (:1825) plus another 8 px from `.value > .chat-used-context` (:249); run text `line-height: 1.5em` at `body-m` (13 px, :424-428) with the last-level `p` margin forced to 0 (:2717-2719). The dot pseudos sit outside the item box (`left:-7px`, mask `-10px`), i.e. in the 3 px padding gutter.

### A.5 TS behaviour

```ts
/* chatThinkingContentPart.ts:58-63 */
const mode = this.configurationService.getValue<string>('chat.agent.thinkingStyle') ?? 'none';
if (mode === 'expanded' || mode === 'collapsedPreview') { this.setExpanded(true); }
else if (mode === 'collapsed') { this.setExpanded(false); }
```

Registered default is `collapsedPreview` (chat.contribution.ts:639-651; enum duplicated as `ThinkingDisplayMode`, common/constants.ts:49-55; key `ThinkingStyle`, constants.ts:19). Its four values are documented in-tree as "collapsed by default", "expanded first, then collapse once we reach a part that is not thinking", "expanded by default", "Do not show the thinking". The code fallback is `'none'`; the shipped default is `'collapsedPreview'`.

**Auto-expand while streaming, collapse when done — yes, but the trigger is the first non-thinking content part, not request completion** (chatListRenderer.ts:1191-1199):

```ts
if (this._currentThinkingPart && content.kind !== 'working' && content.kind !== 'prepareToolInvocation' && content.kind !== 'thinking') {
	if (this.configService.getValue<string>('chat.agent.thinkingStyle') === 'collapsedPreview') {
		this._currentThinkingPart.collapseContent();
	}
	this._currentThinkingPart?.finalizeTitleIfDefault();
	this._currentThinkingPart?.resetId();
	this._currentThinkingPart = undefined;
}
```

`collapseContent()` is `this.setExpanded(false)` (chatThinkingContentPart.ts:108-110). So `collapsedPreview` = expanded at creation, collapses the instant the first markdown/tool/reference part arrives; `collapsed` = collapsed, never auto-expands; `expanded` = expanded, never auto-collapses.

Other lifecycle: an empty thinking part means "finished" and renders nothing (chatListRenderer.ts:1184-1189); cancellation finalizes the title and drops the part (:709-714); streaming reuses the instance and swaps only the inner container (:1525-1526, :1538-1539 → chatThinkingContentPart.ts:142-147); `hasSameContent` is `other?.id !== this.id` with the tool-invocation branch commented out (chatThinkingContentPart.ts:149-161); `appendItem` exists (:137-139) but its caller is commented out — "put thinking parts inside a pinned part. commented out for now." (chatListRenderer.ts:1158-1178).

**Labels — exactly three in 1.104:**

| situation | text | i18n key | source |
| --- | --- | --- | --- |
| default / in progress | `Thinking...` | `chat.thinking.header` | chatThinkingContentPart.ts:35, :49 |
| content starts `**Title**\n\n` | that title | — (content-derived) | chatThinkingContentPart.ts:23-26, :48 |
| finished, title never replaced | `Thought for a few seconds...` | `chat.pinned.thinking.header.done` | chatThinkingContentPart.ts:131 |

```ts
/* chatThinkingContentPart.ts:129-135 */
public finalizeTitleIfDefault(): void {
	if (this.currentTitle === this.defaultTitle) {
		const done = localize('chat.pinned.thinking.header.done', 'Thought for a few seconds...');
		this.setTitle(done);
		this.currentTitle = done;
	}
}
/* :23-26 — title is the model's own "**Title**\n\n" prefix */
const headerMatch = content.match(/^\*\*([^*]+)\*\*\s*\n\n/);
/* :18-21 — provider separator stripped before render */
return raw.replace(/<\|im_sep\|>\*{4,}/g, '').trim();
```

**"Where the duration comes from": nowhere.** The finished label is a fixed string — no timer, no timestamp, no `N seconds` interpolation in the file, and `git grep -n "Thought for\|thinking.header" HEAD -- src` returns only the three lines above. Aria labels update on every toggle: `{0}, expanded` / `{0}, collapsed` (`usedReferencesExpanded` / `usedReferencesCollapsed`, chatCollapsibleContentPart.ts:90-92). Height changes fire on a **microtask** (chatCollapsibleContentPart.ts:74-78) so the list re-measures after layout.

### A.6 Colours (part A)

| token | registry `dark` | Dark+ resolved | used for | source |
| --- | --- | --- | --- | --- |
| `descriptionForeground` | `transparent(foreground,0.7)` | `rgba(204,204,204,0.7)`, ≈ `#8F8F8F` on `#1E1E1E` (`inferred`) | header + body text | baseColors.ts:25-27; chat.css:1873, 2663 |
| `foreground` | `#CCCCCC` | `#CCCCCC` | hover text | baseColors.ts:13-15; chat.css:1915 |
| `chat.requestBorder` | `rgba(255,255,255,0.10)` | ≈ `#2E2E2E` (`inferred`) | body border, dot fill | chatColors.ts:10-14; chat.css:1823, 2706 |
| `list.hoverBackground` | `#2A2D2E` | `#2A2D2E` | header hover bg | listColors.ts:65-67; chat.css:1914 |
| `focusBorder` | `#007FD4` | `#007FD4` | focus-visible outline | baseColors.ts:33-35; chat.css:1926 |
| `sideBar.background` | `#252526` | `#252526` | dot mask | theme.ts:603-606; chat.css:2693 |
| `editor.background` | `#1E1E1E` | `#1E1E1E` | dot mask in editor tab | dark_vs.json:6; chat.css:2723 |
| `icon.foreground` | `#C5C5C5` | `#C5C5C5` | chevron, via `color: inherit` | baseColors.ts:29-31; button.css:36 |

The chevron has no explicit colour — it inherits `descriptionForeground` through `color: inherit !important` (button.css:36) — `inferred`.

### A.7 What part A is NOT

No duration measurement / `Thought for N seconds`; no clock-driven collapse; no `.chat-thinking-text` producer; no `chat-collapsible-header`/`-body` pair; no left border/rail — only the rounded 1 px box around the body.

---

## B. Tool invocation part (`.chat-tool-invocation-part`)

### B.1 Files

`toolInvocationParts/chatToolInvocationPart.ts` (208, outer part); `…/chatToolInvocationSubPart.ts` (51, base + `getIcon()`); `…/chatToolProgressPart.ts` (72, the one-line row); `…/chatInputOutputMarkdownProgressPart.ts` (151, collapsible I/O body); `chatContentParts/chatToolInputOutputContentPart.ts` (370, the widget); `chatContentParts/chatProgressContentPart.ts` (119, `.progress-container`); `toolInvocationParts/chatToolOutputPart.ts` (166, webview output + error); `chatContentParts/media/chatConfirmationWidget.css` (262); `browser/media/chat.css` (2728).

### B.2 Row structure

```ts
/* chatToolInvocationPart.ts:60-63 */
this.domNode = dom.$('.chat-tool-invocation-part');
if (toolInvocation.presentation === 'hidden') { return; }
/* :73-83 — re-renders on completion */
if (toolInvocation.presentation === ToolInvocationPresentation.HiddenAfterComplete && toolInvocation.isComplete) { return; }
this.subPart = partStore.add(this.createToolInvocationSubPart());
this.domNode.appendChild(this.subPart.domNode);
```

Sub-part order (chatToolInvocationPart.ts:140-199): `extensions` data (:142); `confirmationMessages` + terminal (:146) or generic (:148); terminal progress (:154); `resultDetails` array → `ChatResultListSubPart` (:158); `isToolResultOutputDetails` → `ChatToolOutputSubPart` (:162); `isToolResultInputOutputDetails` → `ChatInputOutputMarkdownProgressPart` (:166); input-only while running → same (:182); otherwise `ChatToolProgressSubPart` (:198) — **the default "Read file"/"Ran command" row**.

An auto-approval note is appended after non-terminal sub-parts (chatToolInvocationPart.ts:85-91, :132-137) as italic markdown with class `.chat-tool-approval-message` (chatConfirmationWidget.css:19-23): `margin: -12px 6px 16px; color: var(--vscode-descriptionForeground); font-size: var(--vscode-chat-font-size-body-s)`. Its strings (chatToolInvocationPart.ts:103-120) are `chat.autoapprove.setting` "Auto approved by {0}", `.lmServicePerTool.session` "Auto approved for this session", `.workspace` "Auto approved for this workspace", `.profile` "Auto approved for this profile", plus `edit` "Edit".

The default row is `.progress-container` (flex, gap 7 px) → `div.codicon.codicon-<state>` plus a `.rendered-markdown.progress-step` label (usually one `<p>`):

```ts
/* chatProgressContentPart.ts:54-63 */
const codicon = icon ? icon : this.showSpinner ? ThemeIcon.modify(Codicon.loading, 'spin') : Codicon.check;
const result = this._register(renderer.render(progress.content));
result.element.classList.add('progress-step');
this.domNode = $('.progress-container');
append(this.domNode, iconElement);   // iconElement carries ThemeIcon.asClassNameArray(codicon)
append(this.domNode, result.element);
```

**No expand chevron, no separate sub-label line, no indentation rail in the default row** — it is icon + one markdown line; a tool's "detail" is simply the next line of the same markdown paragraph.

### B.3 Icon state machine and spinner

```ts
/* chatToolInvocationSubPart.ts:37-50 — verbatim */
protected getIcon() {
	const toolInvocation = this.toolInvocation;
	const isSkipped = typeof toolInvocation.isConfirmed !== 'boolean' && toolInvocation.isConfirmed?.type === ToolConfirmKind.Skipped;
	if (isSkipped) { return Codicon.circleSlash; }
	const isConfirmed = typeof toolInvocation.isConfirmed === 'boolean'
		? toolInvocation.isConfirmed
		: toolInvocation.isConfirmed?.type !== ToolConfirmKind.Denied;
	return !isConfirmed ? Codicon.error
		: toolInvocation.isComplete ? Codicon.check
		: ThemeIcon.modify(Codicon.loading, 'spin');
}
```

| state | glyph | colour |
| --- | --- | --- |
| running | `loading` + `codicon-modifier-spin` | `--vscode-icon-foreground` |
| finished OK | `check` | `--vscode-debugIcon-startForeground` |
| denied / false | `error` | `--vscode-icon-foreground` in the row, `--vscode-errorForeground` in the widget title |
| skipped | `circle-slash` | `--vscode-icon-foreground` |

Green check / red error inside the collapsible widget title (chatConfirmationWidget.css:60-65): `.codicon-check { color: var(--vscode-debugIcon-startForeground) !important; }` and `.codicon-error { color: var(--vscode-errorForeground) !important; }`.

The spinner is the loading codicon, not a custom graphic (codicon-modifiers.css:10-29): `@keyframes codicon-spin { 100% { transform: rotate(360deg); } }`, `animation: codicon-spin 1.5s steps(30) infinite` with `animation-duration: 1s !important; animation-timing-function: cubic-bezier(0.53, 0.21, 0.29, 0.67) !important` for `.codicon-loading` ⇒ **1 s, `steps(30)`, `cubic-bezier(0.53,0.21,0.29,0.67)`, infinite**.

### B.4 Exact row metrics

```css
/* chat.css:1934-1977 */
.interactive-item-container .progress-container {
	display: flex;
	align-items: center;
	gap: 7px;
	margin: 0 0 6px 4px;
	/* Tool calls transition from a progress to a collapsible list part, which needs to have this top padding.
	The working progress also can be replaced by a tool progress part. So align this padding so the text doesn't appear to shift. */
	padding-top: 2px;
	> .codicon[class*='codicon-'] { font-size: var(--vscode-chat-font-size-body-s); }
	.codicon {
		/* Very aggressive list styles try to apply focus colors to every codicon in a list row. */
		color: var(--vscode-icon-foreground) !important;
		&.codicon-check { color: var(--vscode-debugIcon-startForeground) !important; }
	}
	.rendered-markdown.progress-step {
		white-space: normal;
		& > p {
			color: var(--vscode-descriptionForeground);
			font-size: var(--vscode-chat-font-size-body-s);
			margin: 0;
			code { font-size: var(--vscode-chat-font-size-body-xs); }
		}
	}
}
```

| metric | value | source |
| --- | --- | --- |
| layout / icon↔label gap | `flex`, `align-items: center` / **7 px** | chat.css:1935-1937 |
| margins / extra top padding | `0 0 6px 4px` / **2 px** | chat.css:1938, 1942 |
| icon size | **12 px**, incl. `::before` | chat.css:1945-1949 |
| label size / colour | **12 px**, `--vscode-descriptionForeground` | chat.css:1966-1967 |
| inline code | **11 px** | chat.css:1970 |
| row height | ≈ **18 px** (`1.5em` on 12 px) `inferred` | chat.css:1961, 424-428 |
| rail / border / background | **none** | — |

There is **no `.chat-tool-invocation-container`** in 1.104 (`git grep -n "chat-tool-invocation"` → only chatToolInvocationPart.ts:60 and chat.css:435); `.chat-used-context` is the collapsible header shared with references and thinking (A.2), not a tool container. The part's only own rule (chat.css:435-509, excerpt):

```css
.interactive-item-container .value > .chat-tool-invocation-part {
	.rendered-markdown p { margin: 0 0 6px 0; opacity: 0.85; }
	.tool-input-output-part { display: flex; flex-wrap: wrap; align-items: center; }
	.tool-input-output-part .expando { display: flex; align-items: center; cursor: pointer; }
	.tool-input-output-part .input-output { display: none; padding: 6px 0; flex-basis: 100%; width: 100%; }
	.tool-input-output-part.expanded .input-output { display: inherit; }
}
```

`.tool-input-output-part` / `.expando` here is **legacy** — no 1.104 code emits it (`git grep` over `contrib/chat/browser` finds `.expando` producers only in `chatTodoListWidget.ts` and chatConfirmationWidget.css:67).

### B.5 Collapsed vs expanded body

Structured I/O renders through `ChatCollapsibleInputOutputContentPart` (chatToolInputOutputContentPart.ts:66) using confirmation-widget markup (:108-157):

```
.chat-confirmation-widget                        (class "collapsed" when closed)
  ├─ .chat-confirmation-widget-title.monaco-text-button.monaco-icon-button
  │    ├─ [icon element] chevron-down | chevron-right
  │    └─ .monaco-button-mdlabel
  │         ├─ .chat-confirmation-widget-title-inner   ← .chat-query-title-part + <small>
  │         └─ .chat-confirmation-widget-title-icon    ← check | error | loading~spin
  └─ .chat-confirmation-widget-message
       └─ <div><h3>Input</h3><div>…</div><h3>Output</h3><div>…</div></div>
```

Visual order is `[chevron] [title …] [state icon]`: the icon element precedes the label and `title-inner { flex-grow: 1 }` pushes `title-icon` right (chatConfirmationWidget.css:43-50).

```ts
/* chatToolInputOutputContentPart.ts:129-143 */
const check = dom.h(isError ? ThemeIcon.asCSSSelector(Codicon.error)
	: output ? ThemeIcon.asCSSSelector(Codicon.check)
	: ThemeIcon.asCSSSelector(ThemeIcon.modify(Codicon.loading, 'spin')));
iconEl.root.appendChild(check.root);
const expanded = this._expanded = observableValue(this, initiallyExpanded);
this._register(autorun(r => {
	const value = expanded.read(r);
	btn.icon = value ? Codicon.chevronDown : Codicon.chevronRight;
	elements.root.classList.toggle('collapsed', !value);
	this._onDidChangeHeight.fire();
}));
```

Collapsed by default and remembered per tool call: a static `WeakMap<IChatToolInvocation | IChatToolInvocationSerialized, boolean> _expandedByDefault` is read as `?? false` at construction and written back on dispose (chatInputOutputMarkdownProgressPart.ts:26-27, :132, :137). While running the title is continuously replaced by the progress message (:139-147): `collapsibleListPart.title = progress.message`.

Expanded content (chatToolInputOutputContentPart.ts:170-177; chatInputOutputMarkdownProgressPart.ts:57-74): `<h3>` `Input` / `Output` (`chat.input` / `chat.output`); code blocks with `hideToolbar: true`, `reserveWidth: 19`, `maxHeightInLines: 13`, `verticalPadding: 5`, `wordWrap: 'on'`, model language `json`.

```css
/* chatConfirmationWidget.css:6-17, 25-50, 72-93, 108-117, 136-138 */
.chat-confirmation-widget {
	border: 1px solid var(--vscode-chat-requestBorder);
	border-radius: 4px; padding: 3px;
	display: flex; flex-wrap: wrap; align-items: center;
}
.chat-confirmation-widget:not(:last-child) { margin-bottom: 16px; }
.chat-confirmation-widget .chat-confirmation-widget-title {
	width: 100%; border-radius: 3px; padding: 3px 8px; user-select: none;
	&.monaco-button { display: flex; align-items: center; border: 0; }
	&:hover  { background: var(--vscode-toolbar-hoverBackground); }
	&:active { background: var(--vscode-toolbar-activeBackground); }
	.monaco-button-mdlabel { display: flex; width: 100%; text-align: left; align-items: center; }
}
.chat-confirmation-widget .chat-confirmation-widget-title-inner { flex-grow: 1; flex-basis: 0; }
.chat-confirmation-widget .chat-confirmation-widget-title-icon  { line-height: 0; }
.chat-confirmation-widget-message h3 { font-weight: 600; margin: 4px 0 8px; font-size: 14px; }
.chat-confirmation-widget .chat-confirmation-widget-message {
	flex-basis: 100%; padding: 0 8px; margin: 8px 0;
}
.chat-confirmation-widget.collapsed .chat-confirmation-widget-message { display: none; }
```

Widget metrics: padding **3 px** (:9), border 1 px `chat.requestBorder` + radius 4 px (:7-8), bottom margin 16 px when not last (:16), header padding **3 px 8 px** at radius 3 px (:28), header height ≈ 24 px with 18 px line-height (`inferred`, button.css:17 + :28), icon column `line-height: 0` (:49), message padding/margin `0 8px` / `8px 0` (:111-112), body heading 14 px/600 at `4px 0 8px` (:90-92), collapsed = `display: none` (:137).

### B.6 The three states

**Running.** Spinning `loading` at 1 s/rev plus progress text, priority `toolInvocation.progress?.message` → `invocationMessage`, live-updated by `autorun` (chatToolProgressPart.ts:40-45). The generic spinner is conditional — `shouldShowSpinner = isResponseVM(element) && !element.isComplete && followingContent.length === 0` (chatProgressContentPart.ts:79-81) — but the tool sub-part passes `forceShowSpinner = undefined`, `forceShowMessage = true` (chatToolProgressPart.ts:70) so tool rows always keep their message. Collapsible variant: title = progress message, trailing `loading~spin`, body collapsed unless the user opened it.

**Finished successfully** (chatToolProgressPart.ts:33-38):

```ts
if (this.toolInvocation.isComplete && this.toolIsConfirmed && this.toolInvocation.pastTenseMessage) {
	const part = this.renderProgressContent(this.toolInvocation.pastTenseMessage);
	this._register(part);
	return part.domNode;
} else {
```

Text switches from `invocationMessage` to `pastTenseMessage` — "Reading file" → "Read file" is a **message supplied by the tool**, not a renderer transform. Icon becomes `check` in `#89D185`; the collapsible variant keeps the past-tense title, shows `check`, stays collapsed.

**Failed / error.** Denied → `Codicon.error` (chatToolInvocationSubPart.ts:43-49); skipped → `Codicon.circleSlash` (:39-42); `isError` in the collapsible widget → `Codicon.error` tinted `--vscode-errorForeground` (chatToolInputOutputContentPart.ts:129-134). Output-render failure has its own UI (chatToolOutputPart.ts:144-160): `.output-error` with `Error rendering the tool output` (`chat.toolOutputError`).

```css
/* chat.css:511-550 — output body */
	.tool-output-part {
		border: 1px solid var(--vscode-widget-border);
		border-radius: 6px;
		background: var(--vscode-editor-background);
		margin: 4px 0; overflow: hidden;
		.output-title {                       /* editorWidget bg, 1px bottom separator */
			padding: 8px 12px;
			background: var(--vscode-editorWidget-background);
			border-bottom: 1px solid var(--vscode-widget-border);
			font-size: var(--vscode-chat-font-size-body-m);
		}
		.output-error {
			margin: 6px 4px; color: var(--vscode-errorForeground);
			.output-error-header { display: flex; align-items: center; gap: 7px; margin-bottom: 4px; }
			.output-error-details {              /* monospace, body-xs */
				font-family: var(--monaco-monospace-font);
				font-size: var(--vscode-chat-font-size-body-xs);
			}
		}
	}
	&:not(:last-child) { margin-bottom: 8px; }
```

Terminal rows use their own box (chatTerminalToolProgressPart.css:6-31) with a markdown title prefixed by the terminal codicon (chatTerminalToolProgressPart.ts:65): `border: 1px solid var(--vscode-chat-requestBorder); border-radius: 4px; padding: 5px 9px; display: flex; justify-content: space-between; flex-direction: column; column-gap: 10px;`.

### B.7 i18n — what is actually in this file

**No "Reading file" / "Running command" strings exist in `contrib/chat`.** A row's wording comes from the *tool implementation* via `invocationMessage` / `pastTenseMessage` (consumed at chatToolProgressPart.ts:43 and :35). The built-in file/terminal tools ship in the Copilot Chat extension (`extensions/copilot`), which is not in this tree.

| key | English | file:line |
| --- | --- | --- |
| `chat.thinking.header` | `Thinking...` | chatThinkingContentPart.ts:35, :49 |
| `chat.pinned.thinking.header.done` | `Thought for a few seconds...` | chatThinkingContentPart.ts:131 |
| `usedReferencesExpanded` / `…Collapsed` | `{0}, expanded` / `{0}, collapsed` | chatCollapsibleContentPart.ts:91 |
| `usedReferencesPlural` / `…Singular` | `Used {0} references` / `Used {0} reference` | chatReferencesContentPart.ts:74-75 |
| `chatCollapsibleList` | `Collapsible Chat References List` | chatReferencesContentPart.ts:229 |
| `workingMessage` | `Working...` | chatProgressContentPart.ts:111 |
| `chat.input` / `chat.output` | `Input` / `Output` | chatToolInputOutputContentPart.ts:170, :177 |
| `loading` | `Rendering tool output...` | chatToolOutputPart.ts:106 |
| `chat.toolOutputError` | `Error rendering the tool output` | chatToolOutputPart.ts:154 |
| `chat.autoapprove.setting` | `Auto approved by {0}` | chatToolInvocationPart.ts:105 |
| `chat.autoapprove.lmServicePerTool.session` | `Auto approved for this session` | chatToolInvocationPart.ts:109 |
| `…​.workspace` / `…​.profile` | `Auto approved for this workspace` / `…profile` | chatToolInvocationPart.ts:111, :113 |
| `edit` | `Edit` | chatToolInvocationPart.ts:113 |
| `chat.saveResources` | `Save As...` | chatToolInputOutputContentPart.ts:289 |
| `chat.saveResources.title` | `Pick folder to save resources` | chatToolInputOutputContentPart.ts:354 |
| `chat.saveResources.reveal` | `Saved resources to {0}` | chatToolInputOutputContentPart.ts:341 |
| `chat.saveResources.progress` | `Saving resources...` | chatToolInputOutputContentPart.ts:330 |
| `chat.saveResources.error` | `Failed to save {0}: {1}` | chatToolInputOutputContentPart.ts:322 |
| `todo.readOperation` | `Read todo list` | common/tools/manageTodoListTool.ts:187 |
| `todo.updatedList` | `Updated todo list` | common/tools/manageTodoListTool.ts:203 |

The one terminal-row-looking string is a **non-localised literal** used when serialising a response to text, not for rendering the row (common/chatModel.ts:471-476): `message = 'Ran terminal command';` with the command line taken from `terminalData.commandLine.userEdited ?? toolEdited ?? original`. (`Ran terminal command` chatModel.ts:473; `Completed`/`Errored` prefixes :488-489; `editsSummary` "Made changes." :439.)

### B.8 Colours (part B)

| token | registry `dark` | Dark+ resolved | used for | source |
| --- | --- | --- | --- | --- |
| `icon.foreground` | `#C5C5C5` | `#C5C5C5` | running / skipped icons | baseColors.ts:29-31; chat.css:1954 |
| `debugIcon.startForeground` | `#89D185` | `#89D185` | success check | debugColors.ts:23-28; chat.css:1957; chatConfirmationWidget.css:61 |
| `errorForeground` | `#F48771` | `#F48771` | denied icon, `.output-error` | baseColors.ts:21-23; chat.css:527, 536 |
| `descriptionForeground` | `rgba(204,204,204,0.7)` | ≈ `#8F8F8F` (`inferred`) | row label, approval note | baseColors.ts:25-27; chat.css:1965; chatConfirmationWidget.css:21 |
| `chat.requestBorder` | `rgba(255,255,255,0.10)` | ≈ `#2E2E2E` (`inferred`) | widget + terminal border | chatColors.ts:10-14; chatConfirmationWidget.css:7, 185; chatTerminalToolProgressPart.css:11 |
| `widget.border` | registry `null`, **Dark+ overrides `#303031`** | `#303031` | `.tool-output-part` frame + title separator | editorColors.ts:343-345; dark_vs.json:31; chat.css:512, 521 |
| `editorWidget.background` | `#252526` | `#252526` | `.output-title` bg | editorColors.ts:49-51; chat.css:520 |
| `editor.background` | `#1E1E1E` | `#1E1E1E` | `.tool-output-part` bg | dark_vs.json:6; chat.css:514 |
| `toolbar.hoverBackground` | `#5a5d5e50` | `#5a5d5e50` | widget title hover | editorColors.ts:350-352; chatConfirmationWidget.css:74 |
| `toolbar.activeBackground` | `lighten(toolbarHoverBackground,0.1)` | ≈ `#6b6e6f50` (`inferred`) | widget title active | editorColors.ts:358-360; chatConfirmationWidget.css:78 |
| `textPreformat.foreground` | `#D7BA7D` | `#D7BA7D` | inline `code` in labels | baseColors.ts:67-69; chat.css:603 |
| `textPreformat.background` | `#FFFFFF1A` | `#FFFFFF1A` | inline `code` bg | baseColors.ts:71-73; chat.css:604 |
| `monaco-monospace-font` | system mono stack | — | `.output-error-details` | chat.css:541 |

Inline code matters because tool labels quote paths and commands (chat.css:596-609): `padding: 1px 3px`, `radius: 4px`, `white-space: pre-wrap`, `font-size: body-s`, colours from `textPreformat.*`.

### B.9 What part B is NOT

No `.chat-tool-invocation-container`; no `.tool-input-output-part` / `.expando` producer (legacy CSS, chat.css:484-509); no per-tool translated progress strings inside `contrib/chat` (B.7); no custom spinner graphic, no left rail, no indent beyond the 4 px `margin-left`.

---

## C. Context-window usage indicator

### C.1 1.104.0 has none

**No context-window usage widget, no token-budget meter in the chat input, no `ChatContextUsage` type.** Evidence:

- `git grep -n -i -E "contextUsage|context-window|contextWindow|tokenUsage|usedTokens" HEAD -- src extensions` → no `contrib/chat` match; only unrelated `contextWindowId` window-management identifiers in `platform/windows`, `platform/menubar`, `platform/native`.
- `git grep -n "chat-used-context"` → only the reference list and the thinking part (§A.2), never a numeric budget.
- `browser/chatInputPart.ts` (1652 lines) has no token/budget element: `token|budget|usage` matches only `CancellationToken`.
- `languageModelToolsService.ts:121` declares `tokenBudget?: number`, but that is provider/tool metadata, not a rendered affordance.

`IChatUsedContext` is a list of files/snippets the model looked at, not a budget (common/chatService.ts:81-86, `kind: 'usedContext'`), surfaced as `ChatUsedReferencesListContentPart` / `ChatCollapsibleListContentPart` — the `.chat-used-context` collapsible from §A.2, labelled (chatReferencesContentPart.ts:73-75) by `usedReferencesPlural` "Used {0} references" / `usedReferencesSingular` "Used {0} reference".

So 1.104's "used context" affordance is a **count of references**, collapsed above the response body. List rows are **22 px** (`CollapsibleListDelegate.getHeight() { return 22; }`, chatReferencesContentPart.ts:275-279), padding 4px 3px, per-row radius 2px (chat.css:1861-1863); `.chat-used-context-list .monaco-list` is borderless with radius 4 px (chat.css:1673-1677).

Closest things to mirror: the `.chat-used-context` collapsible; the status-bar entry (§C.3); the chat-input toolbar right slot (§C.2 — model picker only). A true context-window meter must come from a **newer** VS Code; do not present an invented one as 1.104.

### C.2 What the chat input area contains

```
.interactive-input-part
  ├─ .interactive-input-followups
  ├─ .chat-editing-session
  └─ .interactive-input-and-side-toolbar
       └─ .chat-input-container
            ├─ .chat-attachments-container ( .chat-attachment-toolbar / .chat-related-files /
            │                                 .chat-attached-context ← "@file" chips ) 
            ├─ .chat-editor-container
            └─ .chat-input-toolbars
```

(chatInputPart.ts:1051-1065.)

```css
/* chat.css:1340-1346 */
.interactive-session .interactive-input-part {
	margin: 0px 16px; padding: 4px 0 12px 0px;
	display: flex; flex-direction: column; gap: 4px; }
/* chat.css:727-736 */
.interactive-session .chat-input-container {
	box-sizing: border-box; cursor: text;
	background-color: var(--vscode-input-background);
	border: 1px solid var(--vscode-input-border, transparent);
	border-radius: 4px;
	padding: 0 6px 6px 6px;   /* top padding is inside the editor widget */
	max-width: 100%; }
/* chat.css:1073-1075 */
.interactive-session .chat-input-container.focused { border-color: var(--vscode-focusBorder); }
/* chat.css:1475-1483, 1108-1114 */
.interactive-session .chat-input-container .chat-attached-context { display: contents; }
.interactive-session .chat-attached-context { display: flex; flex-wrap: wrap; gap: 4px; }
.interactive-session .chat-input-toolbars { display: flex; }
.interactive-session .chat-input-toolbars :first-child { margin-right: auto; }
```

The right end of the toolbar holds only the model picker (chat.css:1159-1170): `height: 16px`, `padding: 3px 0 3px 6px`, chevron 12 px with `margin-left: 2px`. **Nothing is ever rendered to its right in 1.104.**

### C.3 The status-bar item the chat contribution registers

One, `ChatStatusBarEntry` (browser/chatStatus.ts:107), registered at chat.contribution.ts:888 with `WorkbenchPhase.BlockRestore`; id `workbench.contrib.chatStatusBarEntry` (chatStatus.ts:109).

```ts
/* chatStatus.ts:132-144 — registration, verbatim */
private update(): void {
	const sentiment = this.chatEntitlementService.sentiment;
	if (!sentiment.hidden) {
		const props = this.getEntryProps();
		if (this.entry) {
			this.entry.update(props);
		} else {
			this.entry = this.statusbarService.addEntry(props, 'chat.statusBarEntry', StatusbarAlignment.RIGHT, { location: { id: 'status.editor.mode', priority: 100.1 }, alignment: StatusbarAlignment.RIGHT });
		}
	} else {
		this.entry?.dispose();
		this.entry = undefined;
	}
}
```

| property | value | source |
| --- | --- | --- |
| id / alignment | `'chat.statusBarEntry'` / `StatusbarAlignment.RIGHT` | chatStatus.ts:139 |
| secondary group | `{ location: { id: 'status.editor.mode', priority: 100.1 }, alignment: RIGHT }` — groups with the editor-mode chip | :139 |
| default text / aria | `` `$(copilot)` `` / `Copilot Status` (`chatStatus`) | :178-179 |
| `name` | `Copilot Status` (`chatStatus`) | :259 |
| `command` | `ShowTooltipCommand` (click opens the rich tooltip) | :262 |
| `showInAllWindows` | `true` | :263 |
| `kind` | `'prominent'` for setup / signed-out / quota states | :200, :218, :234, :264 |
| `tooltip` | element renderer, not a string: `{ element: (token) => this.dashboard.value.show(token) }` | :265 |
| hidden when | `sentiment.hidden` (entry disposed) | :141-144 |
| refresh triggers | quota-exceeded, sentiment, entitlement, snoozing, sessions-in-progress, active-editor change, active-editor language change, one config change | :147-175 |

Text states (`getEntryProps`, chatStatus.ts:177-269):

| condition | text | aria label | kind |
| --- | --- | --- | --- |
| new user, setup skipped/entitled/pro/free | `$(copilot) Finish Setup` | `Finish Setup` | `prominent` |
| disabled or untrusted | `$(copilot-unavailable)` | `Copilot Disabled` | — |
| signed out | `$(copilot-not-connected) Signed out` | `Signed out` | `prominent` |
| free, chat quota out | `$(copilot-warning) Chat quota reached` | same | `prominent` |
| free, completions quota out | `$(copilot-warning) Completions quota reached` | same | `prominent` |
| free, both out | `$(copilot-warning) Quota reached` | same | `prominent` |
| completions disabled | `$(copilot-unavailable)` | `Code completions disabled` | — |
| completions snoozed | `$(copilot-snooze)` | `Code completions snoozed` | — |

In-progress sessions prepend a spinner and extend the aria label (chatStatus.ts:250-256): `text = `$(loading~spin)\u00A0${text}`` plus `", N chat session(s) in progress"`. A second, unrelated chat-contrib status item — voice keyword activation — registers independently (electron-browser/actions/voiceChatActions.ts:1232): `addEntry(props, 'status.voiceKeywordActivation', StatusbarAlignment.RIGHT, 103)`.

### C.4 The rich tooltip and its quota gauge

`ChatStatusDashboard` builds `div.chat-status-bar-entry-tooltip` (chatStatus.ts:327), styled in `browser/media/chatStatus.css`. The gauge is the only "budget bar" in 1.104 and it measures **quota**, not context:

```css
/* chatStatus.css:8-38 */
.chat-status-bar-entry-tooltip { margin-top: 4px; margin-bottom: 4px; }
.chat-status-bar-entry-tooltip div.header {
	display: flex; align-items: center;
	color: var(--vscode-descriptionForeground);
	margin-bottom: 4px; font-weight: 600; }
.chat-status-bar-entry-tooltip div.description {
	font-size: 11px; color: var(--vscode-descriptionForeground); }
/* chatStatus.css:51-95 */
.chat-status-bar-entry-tooltip .quota-indicator .quota-bar {
	width: 100%; height: 4px;
	background-color: var(--vscode-gauge-background);
	border-radius: 4px;
	border: 1px solid var(--vscode-gauge-border);
	margin: 4px 0; }
.chat-status-bar-entry-tooltip .quota-indicator .quota-bar .quota-bit {
	height: 100%;
	background-color: var(--vscode-gauge-foreground);
	border-radius: 4px; }
/* .warning / .error variants swap in gauge-{warning,error}{Background,Foreground} */
```

| metric | value | source |
| --- | --- | --- |
| gauge bar | **4 px** tall, radius 4 px, 1 px border, margin `4px 0` | chatStatus.css:66-72 |
| gauge fill | full height, radius 4 px | :75-79 |
| label row | `space-between`, gap 20 px, margin-bottom 3 px | :55-60 |
| quota block / tooltip | 6 px bottom / 4 px top+bottom | :52, :9-10 |
| header / description | weight 600, margin-bottom 4 px / **11 px** | :18-24, :31 |
| settings checkbox | **14×14 px**, margin-right 5 px | :110-114 |
| snooze button | `padding: 2px 8px` | :140 |

Contribution rows use `.contribution .body` gap 5 px with `.detail-item` right-aligned in `descriptionForeground` (chatStatus.css:165-183); third-party entries are `label / description / detail` (chatStatusItemService.ts:29-34).

### C.5 Colours (part C)

| token | registry `dark` | Dark+ resolved | used for | source |
| --- | --- | --- | --- | --- |
| `descriptionForeground` | `rgba(204,204,204,0.7)` | ≈ `#8F8F8F` (`inferred`) | tooltip header/description/quota value, used-context label | baseColors.ts:25-27; chatStatus.css:21, 32, 63 |
| `disabledForeground` | `#CCCCCC80` | `#CCCCCC80` | disabled setting/snooze labels | baseColors.ts:17-19; chatStatus.css:121, 156 |
| `gauge.foreground` | `inputValidationInfoBorder` = `#007acc` | `#007ACC` | quota fill | chatStatus.ts:48-53; inputColors.ts:62-64 |
| `gauge.background` | `transparent(gauge.foreground,0.3)` | `rgba(0,122,204,0.3)` | quota track | chatStatus.ts:55-60 |
| `gauge.border` | `dark: null` | unset → no visible border in Dark+ (`inferred`) | quota bar border | chatStatus.ts:62-67 |
| `gauge.warningForeground` | `inputValidationWarningBorder` = `#B89500` | `#B89500` | warning fill | chatStatus.ts:69-74; inputColors.ts:74-76 |
| `gauge.warningBackground` | `transparent(…,0.3)` | `rgba(184,149,0,0.3)` | warning track | chatStatus.ts:76-81 |
| `gauge.errorForeground` | `inputValidationErrorBorder` = `#BE1100` | `#BE1100` | error fill | chatStatus.ts:83-88; inputColors.ts:86-88 |
| `gauge.errorBackground` | `transparent(…,0.3)` | `rgba(190,17,0,0.3)` | error track | chatStatus.ts:90-95 |
| `input.background` | `#3C3C3C` | `#3C3C3C` | chat input bg | inputColors.ts:19-21; chat.css:730 |
| `input.border` | `dark: null` | falls back to `var(..., transparent)` → **no border in Dark+** | chat input border | inputColors.ts:27-29; chat.css:731 |
| `focusBorder` | `#007FD4` | `#007FD4` | focused input | baseColors.ts:33-35; chat.css:1074 |
| `notificationsWarningIcon.foreground` | `editorWarning.foreground` = `#CCA700` | `#CCA700` | warning codicon in used-context list | theme.ts:794; chat.css:1280 |
| `notificationsErrorIcon.foreground` | `editorError.foreground` = `#F14C4C` | `#F14C4C` | error chip | theme.ts:792; chat.css:1314 |
| `notificationsInfoIcon.foreground` | `editorInfo.foreground` = `#3794FF` | `#3794FF` | info codicon | theme.ts:796 |
| `statusBarItem.remoteForeground` / `…Background` | Dark+ `#FFF` / `#16825D` | `#FFFFFF` / `#16825D` | reference only | dark_vs.json:21-22 |
| `chat.slashCommandBackground` / `…Foreground` | `#26477866` / `#85b6ff` | same | command/resource chip | chatColors.ts:22-32; chat.css:1680-1681 |
| `chat.editedFileForeground` | `#E2C08D` | `#E2C08D` | edited-file entries | chatColors.ts:46-55 |
| `chat.linesAddedForeground` / `…RemovedForeground` | `#54B054` / `#FC6A6A` | same | `+N` / `-N` | chatColors.ts:67-75; chat.css:1795, 1802 |
| `chat.checkpointSeparator` | `#585858` | `#585858` | checkpoint separator | chatColors.ts:63-65 |
| `list.hoverBackground` / `list.activeSelectionBackground` | `#2A2D2E` / `#04395E` | same | used-context row hover / selection | listColors.ts; chat.css:1858 |

### C.6 What part C is NOT

No context-window meter, no `%`/token readout, no `ChatContextUsage` component; no `chat/contextUsage` service, key or file in `src` or `extensions`; no token count in the status bar — the chat item is **Copilot status** (a copilot codicon plus a state word). `gauge.*` measures **quota** and only inside the status-item tooltip; do not reuse it as a context indicator without saying so.

---

## Porting summary

1. Collapsible chrome, shared by thinking and "Used N references": root `.chat-used-context` (flex column, gap 2 px, margin-bottom 8 px); header button `padding: 2px 6px 2px 2px`, radius 4 px, `gap: 4px`, 12 px `descriptionForeground`; chevron **12 px, left of label**; body = 1 px `chat.requestBorder` box, radius 4 px, `padding: 4px 3px`; **no header/body separator**; default `_isExpanded(false)`.
2. Thinking runs: `padding: 6px 12px`, 7×7 dot at `left:-7px; top:12px`, mask 13×16 at `left:-10px; top:8px`.
3. Thinking default `collapsedPreview`: expanded, collapsing at the **first non-thinking part**; `Thinking...` → `Thought for a few seconds...` (fixed string, no timer).
4. Tool row: 12 px codicon + 7 px gap + 12 px markdown, margins `0 0 6px 4px`, `padding-top: 2px`; icon per denied/skipped/complete/running; success `#89D185`; spinner is `codicon-loading` at 1 s `steps(30)`.
5. Structured tool I/O: `.chat-confirmation-widget`, padding 3 px, radius 4 px, header `3px 8px`, collapsed by default and remembered per call, `Input`/`Output` `h3` at 14 px/600, `json` code blocks capped at 13 lines with no toolbar.
6. No context-window affordance exists in 1.104. Mirror `chat.statusBarEntry` (RIGHT, `status.editor.mode` priority 100.1) if a status item is wanted, and source any token-budget UI from a newer VS Code rather than inventing it.
