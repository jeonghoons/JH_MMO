"""WorldTools.world_step 하나를 불러 결과를 출력한다.

사용: python Tools/Editor/step.py <step> ['<args json>'] [최대 글자수=1500]
대상 월드 정의는 환경변수 JM_WORLD(기본 continent01)로 고른다.
"""
import os
import sys

from mcp_client import McpClient, return_text


def world_step(client, step, args_json=""):
    args = {"name": os.environ.get("JM_WORLD", "continent01"), "step": step, "args_json": args_json}
    return return_text(client.call_tool("jm_mcp.toolset.WorldTools", "world_step", args))


def main():
    args_json = sys.argv[2] if len(sys.argv) > 2 else ""
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1500
    print(world_step(McpClient("step"), sys.argv[1], args_json)[:limit])


if __name__ == "__main__":
    main()
