"""에디터 MCP(127.0.0.1:8000) JSON-RPC 연결. 같은 폴더의 call·step·shot·perf가 함께 쓴다."""
import json
import urllib.request

URL = "http://127.0.0.1:8000/mcp"


class McpClient:
    def __init__(self, name):
        self._session = None
        self._next_id = 1
        self._rpc("initialize", {"protocolVersion": "2025-03-26", "capabilities": {}, "clientInfo": {"name": name, "version": "1"}})
        self._rpc("notifications/initialized", notify=True)

    def call_tool(self, toolset, tool, args, timeout=900):
        """도구 하나를 부르고 result를 돌려준다. 실패하면 RuntimeError."""
        message = self._rpc("tools/call", {"name": "call_tool", "arguments": {"toolset_name": toolset, "tool_name": tool, "arguments": args}}, timeout=timeout)
        result = message.get("result", {})
        if "error" in message or result.get("isError"):
            raise RuntimeError(json.dumps(message.get("error", result), ensure_ascii=False)[:600])
        return result

    def _rpc(self, method, params=None, notify=False, timeout=180):
        body = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            body["params"] = params
        if not notify:
            body["id"] = self._next_id
            self._next_id += 1
        request = urllib.request.Request(URL, data=json.dumps(body).encode("utf-8"), method="POST")
        request.add_header("Content-Type", "application/json")
        request.add_header("Accept", "application/json, text/event-stream")
        if self._session:
            request.add_header("Mcp-Session-Id", self._session)
        with urllib.request.urlopen(request, timeout=timeout) as response:
            self._session = response.headers.get("Mcp-Session-Id") or self._session
            raw = response.read().decode("utf-8", "replace")
        return None if notify else _find_reply(raw)


def _find_reply(raw):
    """JSON 한 덩어리 또는 event-stream에서 응답 메시지를 찾는다."""
    for line in [raw, *raw.splitlines()]:
        line = line[5:].strip() if line.startswith("data:") else line
        try:
            message = json.loads(line)
        except ValueError:
            continue
        if isinstance(message, dict) and ("result" in message or "error" in message):
            return message
    raise RuntimeError("응답에 결과가 없음: " + raw[:300])


def return_text(result):
    """call_tool 결과의 returnValue를 글자로 돌려준다."""
    content = result.get("content") or [{}]
    text = content[0].get("text", json.dumps(result, ensure_ascii=False))
    try:
        value = json.loads(text).get("returnValue", text)
    except (ValueError, AttributeError):
        return text
    return value if isinstance(value, str) else json.dumps(value, ensure_ascii=False)
