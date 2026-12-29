#!/usr/bin/env python3
"""대화창이 AI 서비스에 보내는 글이 그 회사의 규격에 맞는지, 회사가 내는 공식 SDK 의 타입으로 본다.

    python3 -m venv v && v/bin/pip install openai anthropic google-genai
    PD_AI_KEEP=/tmp/asked PD_SELFTEST_ONLY=chat PocketDAW --selftest
    v/bin/python tools/check_ai_requests.py /tmp/asked

시험의 흉내 서버(src/tests/FakeMinds.h)가 받은 글을 그대로 남긴 것을 본다. 모르는 칸이 하나라도 있으면 실패한다: 진짜 서버는 모르는 칸을 거절한다."""
import json
import pathlib
import sys
import typing

import pydantic
import typing_extensions


def strict(root) -> pydantic.TypeAdapter:
    """TypedDict 로 된 규격을, 모르는 칸을 받지 않게 해서 검사기로 만든다"""
    seen = set()

    def walk(t):
        if isinstance(t, typing.ForwardRef) or id(t) in seen:
            return
        seen.add(id(t))
        for a in typing_extensions.get_args(t):
            walk(a)
        if typing_extensions.is_typeddict(t) or typing.is_typeddict(t):
            t.__pydantic_config__ = pydantic.ConfigDict(extra="forbid", arbitrary_types_allowed=True)
            for a in typing_extensions.get_type_hints(t, include_extras=True).values():
                walk(a)

    walk(root)
    return pydantic.TypeAdapter(root)


def deep(v):
    """pydantic 은 Iterable 을 조금씩 읽어서, 끝까지 읽어야 그 속도 본다"""
    if isinstance(v, dict):
        return {k: deep(x) for k, x in v.items()}
    if isinstance(v, (list, tuple)) or (hasattr(v, "__next__") and not isinstance(v, (str, bytes))):
        return [deep(x) for x in v]
    return v


def main() -> int:
    from anthropic.types.message_create_params import MessageCreateParamsStreaming
    from google.genai import types as genai
    from openai.types.responses.response_create_params import ResponseCreateParamsStreaming

    openai_body, claude_body = strict(ResponseCreateParamsStreaming), strict(MessageCreateParamsStreaming)

    def gemini_body(body: dict):
        known = {"contents", "systemInstruction", "tools", "toolConfig", "generationConfig", "safetySettings", "cachedContent"}
        assert set(body) <= known, f"unknown: {set(body) - known}"
        for c in body["contents"]:
            genai.Content.model_validate(c, strict=False)
        genai.Content.model_validate(body["systemInstruction"])
        for t in body["tools"]:
            genai.Tool.model_validate(t)
        if "generationConfig" in body:
            genai.GenerationConfig.model_validate(body["generationConfig"])

    checks = {"chatgpt": lambda b: deep(openai_body.validate_python(b)), "claude": lambda b: deep(claude_body.validate_python(b)), "gemini": gemini_body}
    count, bad = dict.fromkeys(checks, 0), 0
    for f in sorted(pathlib.Path(sys.argv[1]).glob("*.json")):
        who = f.name.split("-")[0]
        count[who] += 1
        try:
            checks[who](json.loads(f.read_text()))
        except (pydantic.ValidationError, AssertionError) as e:
            bad += 1
            if bad <= 5:
                print(f"{f.name}: {str(e)[:3000]}")
    print(", ".join(f"{k} {n}" for k, n in count.items()), "requests,", bad, "not as the service wants")
    # 검사기가 정말로 가리는지: 모르는 칸과 빠진 칸을 넣어 본다
    for who, (f, spoil) in {"chatgpt": ("input", lambda b: b["input"][0].update(oops=1)), "claude": ("messages", lambda b: b["messages"][0].update(oops=1)), "gemini": ("contents", lambda b: b["contents"][0].update(oops=1))}.items():
        sample = next(iter(sorted(pathlib.Path(sys.argv[1]).glob(who + "-*.json"))), None)
        if sample is None:
            print("nothing from", who)
            bad += 1
            continue
        body = json.loads(sample.read_text())
        spoil(body)
        try:
            checks[who](body)
            print("the check for", who, "does not notice an unknown field")
            bad += 1
        except (pydantic.ValidationError, AssertionError):
            pass
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
