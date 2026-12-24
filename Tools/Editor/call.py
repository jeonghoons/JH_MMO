"""에디터 MCP 도구 하나를 불러 결과(returnValue)를 파일에 저장한다.

사용: python Tools/Editor/call.py <toolset> <tool> '<args json>' <out.json>
"""
import json
import sys

from mcp_client import McpClient, return_text


def main():
    toolset, tool, args_json, out = sys.argv[1:5]
    text = return_text(McpClient("call").call_tool(toolset, tool, json.loads(args_json)))
    with open(out, "w", encoding="utf-8") as f:
        f.write(text)
    print("saved", out, len(text))


if __name__ == "__main__":
    main()
