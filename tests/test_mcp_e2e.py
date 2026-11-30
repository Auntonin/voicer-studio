"""Real end-to-end MCP stdio gateway tests against a live MainWindow and AgentBridge."""
from __future__ import annotations

import asyncio
from concurrent.futures import ThreadPoolExecutor
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import time

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
import pytest

from config import SUBPROCESS_FLAGS
from core import agent_credentials as credentials
from core.agent_commands import CommandError, SCOPES
from core.agent_setup import find_gateway_python
from gui.agent_bridge import AgentBridge
from test_agent_bridge import pump, window

HAS_MCP = importlib.util.find_spec('mcp') is not None
ROOT = Path(__file__).resolve().parents[1]
ENTRY = ROOT / 'scripts' / 'mcp_server.py'

EXPECTED_TOOLS = frozenset({
    'get_app_status', 'request_import_media', 'get_project_summary', 'list_dialogues',
    'propose_dialogue_edits', 'request_save_project', 'request_pipeline', 'request_export',
    'get_job_status', 'cancel_job', 'analyze_clip_voice',
    'create_character', 'rename_character', 'remove_character', 'clear_reference_voice',
    'enroll_reference_voice', 'apply_confident_voice_match', 'split_clip', 'merge_next_clip',
    'set_clip_timing', 'create_clip', 'delete_clip', 'regenerate_clip_audio',
    'regenerate_clip_frame', 'undo_project', 'redo_project',
})


def _exercise(app, async_test, timeout=30):
    with ThreadPoolExecutor(max_workers=1) as pool:
        future = pool.submit(asyncio.run, async_test())
        deadline = time.monotonic() + timeout
        while not future.done() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(.001)
        assert future.done(), 'MCP E2E async test exceeded deadline'
        return future.result()


def _parameters(ticket):
    from mcp.client.stdio import StdioServerParameters
    return StdioServerParameters(
        command=str(Path(sys.executable).resolve()),
        args=[str(ENTRY)],
        cwd=str(ROOT.parent),
        env={**os.environ, 'VOICER_AGENT_ENDPOINT': ticket.endpoint,
             'VOICER_AGENT_CREDENTIAL': ticket.credential},
    )


def _run_subprocess_pumping(app, cmd, *, cwd=ROOT, env=None, timeout=45):
    proc = subprocess.Popen(
        cmd,
        cwd=str(cwd),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        creationflags=SUBPROCESS_FLAGS,
    )
    deadline = time.monotonic() + timeout
    try:
        while proc.poll() is None:
            app.processEvents()
            if time.monotonic() >= deadline:
                proc.kill()
                proc.wait(timeout=5)
                raise AssertionError(f'Subprocess timed out after {timeout}s: {cmd}')
            time.sleep(.005)
        stdout, stderr = proc.communicate(timeout=5)
        app.processEvents()
        return proc.returncode, stdout, stderr
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=5)


@pytest.mark.skipif(not HAS_MCP, reason='Optional mcp SDK is not installed in this Python environment')
def test_e2e_stdio_full_workflow_and_tools(window):
    from mcp.client.session import ClientSession
    from mcp.client.stdio import stdio_client

    win, app = window
    bridge = AgentBridge(win.agent_commands(), win)
    ticket = bridge.open_session(SCOPES, approval_mode='always')

    async def run():
        async with stdio_client(_parameters(ticket)) as (read, write):
            async with ClientSession(read, write, read_timeout_seconds=10) as session:
                initialized = await session.initialize()
                assert initialized.protocol_version == '2025-11-25'

                tools = (await session.list_tools()).tools
                assert {t.name for t in tools} == EXPECTED_TOOLS

                status = (await session.call_tool('get_app_status', {})).structured_content
                assert status['approval_mode'] == 'always'
                assert set(status['scopes']) == SCOPES

                summary = (await session.call_tool('get_project_summary', {})).structured_content
                assert summary['clip_count'] == 1
                assert summary['speaker_count'] == 2

                async def get_page():
                    deadline = time.monotonic() + 5
                    while True:
                        res = await session.call_tool('list_dialogues', {'limit': 10})
                        if not res.is_error:
                            return res.structured_content
                        assert res.structured_content['code'] == 'BUSY', res.structured_content
                        assert time.monotonic() < deadline
                        await asyncio.sleep(.01)

                seq = 0

                async def call_mut(tool, **fields):
                    nonlocal seq
                    current = await get_page()
                    seq += 1
                    payload = {
                        'project_epoch': current['project_epoch'],
                        'expected_revision': current['revision'],
                        'idempotency_key': f'e2e-{seq}',
                        **fields,
                    }
                    submitted = await session.call_tool(tool, payload)
                    assert not submitted.is_error, submitted.structured_content
                    job_id = submitted.structured_content['job_id']
                    deadline = time.monotonic() + 8
                    while True:
                        job = (await session.call_tool('get_job_status', {'job_id': job_id})).structured_content
                        if job['state'] in ('succeeded', 'failed', 'cancelled'):
                            assert job['state'] == 'succeeded', job
                            return job
                        assert time.monotonic() < deadline
                        await asyncio.sleep(.01)

                await call_mut('create_character', name='E2E Hero')
                page = await get_page()
                hero_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'E2E Hero')

                await call_mut('rename_character', speaker_ref=hero_ref, name='E2E Renamed')
                page = await get_page()
                renamed_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'E2E Renamed')
                clip_ref = page['dialogues'][0]['clip_ref']

                await call_mut('propose_dialogue_edits', operation='caption', clip_ref=clip_ref, caption='E2E caption')
                page = await get_page()
                renamed_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'E2E Renamed')
                clip_ref = page['dialogues'][0]['clip_ref']
                await call_mut('propose_dialogue_edits', operation='speaker', clip_ref=clip_ref, speaker_ref=renamed_ref)

                page = await get_page()
                clip_ref = page['dialogues'][0]['clip_ref']
                await call_mut('split_clip', clip_ref=clip_ref, time=2.0)
                page = await get_page()
                assert page['clip_count'] == 2

                await call_mut('merge_next_clip', clip_ref=page['dialogues'][0]['clip_ref'])
                page = await get_page()
                assert page['clip_count'] == 1

                await call_mut('set_clip_timing', clip_ref=page['dialogues'][0]['clip_ref'], start=1.2, end=3.5)

    try:
        _exercise(app, run)
        pump(app, lambda: not bridge.connected_clients())
        assert len(win._state.active_dialogues()) == 1
        clip = win._state.dialogues[0]
        assert clip.caption == 'E2E caption'
        assert win._state.speakers[clip.speaker_id].display_name == 'E2E Renamed'
        assert clip.start == 1.2 and clip.end == 3.5
    finally:
        bridge.close()


@pytest.mark.skipif(not HAS_MCP, reason='Optional mcp SDK is not installed in this Python environment')
def test_e2e_stdio_errors_revision_permission_and_invalid_argument(window):
    from mcp.client.session import ClientSession
    from mcp.client.stdio import stdio_client

    win, app = window
    bridge = AgentBridge(win.agent_commands(), win)
    ticket = bridge.open_session({'read_project', 'edit_caption'}, approval_mode='always')

    async def run():
        async with stdio_client(_parameters(ticket)) as (read, write):
            async with ClientSession(read, write, read_timeout_seconds=10) as session:
                await session.initialize()

                # INVALID_ARGUMENT: bad schema / extra fields
                for bad_args in ({'limit': 0}, {'limit': 101}, {'limit': 1, 'unexpected': True}):
                    res = await session.call_tool('list_dialogues', bad_args)
                    assert res.is_error and res.structured_content['code'] == 'INVALID_ARGUMENT'

                page = (await session.call_tool('list_dialogues', {'limit': 1})).structured_content
                base = {'project_epoch': page['project_epoch'], 'expected_revision': page['revision']}

                # PERMISSION_DENIED: tool or operation outside granted scopes
                denied_tool = await session.call_tool('create_character', {**base, 'idempotency_key': 'perm-1', 'name': 'No'})
                assert denied_tool.is_error and denied_tool.structured_content['code'] == 'PERMISSION_DENIED'

                denied_op = await session.call_tool('propose_dialogue_edits', {
                    **base, 'operation': 'speaker', 'clip_ref': page['dialogues'][0]['clip_ref'],
                    'speaker_ref': page['speakers'][1]['speaker_ref'], 'idempotency_key': 'perm-2',
                })
                assert denied_op.is_error and denied_op.structured_content['code'] == 'PERMISSION_DENIED'

                # REVISION_CONFLICT: stale or mismatched expected_revision
                conflict = await session.call_tool('propose_dialogue_edits', {
                    'project_epoch': page['project_epoch'],
                    'expected_revision': page['revision'] + 99,
                    'operation': 'caption',
                    'clip_ref': page['dialogues'][0]['clip_ref'],
                    'caption': 'Should fail revision',
                    'idempotency_key': 'rev-conflict',
                })
                assert conflict.is_error and conflict.structured_content['code'] == 'REVISION_CONFLICT'

    try:
        _exercise(app, run)
        pump(app, lambda: not bridge.connected_clients())
        assert win._state.dialogues[0].caption == 'original caption'
    finally:
        bridge.close()


_GATEWAY_ROUNDTRIP_SCRIPT = r"""
import asyncio
import json
import sys
import time
from mcp.client.session import ClientSession
from mcp.client.stdio import StdioServerParameters, stdio_client

entry, full_ref, restricted_ref = sys.argv[1], sys.argv[2], sys.argv[3]

EXPECTED = {
    'get_app_status', 'request_import_media', 'get_project_summary', 'list_dialogues',
    'propose_dialogue_edits', 'request_save_project', 'request_pipeline', 'request_export',
    'get_job_status', 'cancel_job', 'analyze_clip_voice',
    'create_character', 'rename_character', 'remove_character', 'clear_reference_voice',
    'enroll_reference_voice', 'apply_confident_voice_match', 'split_clip', 'merge_next_clip',
    'set_clip_timing', 'create_clip', 'delete_clip', 'regenerate_clip_audio',
    'regenerate_clip_frame', 'undo_project', 'redo_project',
}

async def main():
    full_params = StdioServerParameters(command=sys.executable, args=[entry, '--session', full_ref])
    async with stdio_client(full_params) as (read, write):
        async with ClientSession(read, write, read_timeout_seconds=10) as session:
            init = await session.initialize()
            assert init.protocol_version == '2025-11-25', init.protocol_version
            tools = {t.name for t in (await session.list_tools()).tools}
            assert tools == EXPECTED, f'Tool mismatch: {tools ^ EXPECTED}'

            status = (await session.call_tool('get_app_status', {})).structured_content
            assert status['approval_mode'] == 'always'

            summary = (await session.call_tool('get_project_summary', {})).structured_content
            assert summary['clip_count'] == 1

            async def get_page():
                deadline = time.monotonic() + 5
                while True:
                    res = await session.call_tool('list_dialogues', {'limit': 10})
                    if not res.is_error:
                        return res.structured_content
                    assert res.structured_content['code'] == 'BUSY', res.structured_content
                    assert time.monotonic() < deadline
                    await asyncio.sleep(0.01)

            seq = 0
            async def mutate(tool, **fields):
                nonlocal seq
                cur = await get_page()
                seq += 1
                sub = await session.call_tool(tool, {
                    'project_epoch': cur['project_epoch'],
                    'expected_revision': cur['revision'],
                    'idempotency_key': f'gw-{seq}',
                    **fields,
                })
                assert not sub.is_error, sub.structured_content
                job_id = sub.structured_content['job_id']
                deadline = time.monotonic() + 8
                while True:
                    job = (await session.call_tool('get_job_status', {'job_id': job_id})).structured_content
                    if job['state'] in ('succeeded', 'failed', 'cancelled'):
                        assert job['state'] == 'succeeded', job
                        return job
                    assert time.monotonic() < deadline
                    await asyncio.sleep(0.01)

            await mutate('create_character', name='GW Hero')
            page = await get_page()
            hero_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'GW Hero')
            await mutate('rename_character', speaker_ref=hero_ref, name='GW Renamed')

            page = await get_page()
            renamed_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'GW Renamed')
            clip_ref = page['dialogues'][0]['clip_ref']
            await mutate('propose_dialogue_edits', operation='caption', clip_ref=clip_ref, caption='GW caption')
            page = await get_page()
            renamed_ref = next(s['speaker_ref'] for s in page['speakers'] if s['name'] == 'GW Renamed')
            clip_ref = page['dialogues'][0]['clip_ref']
            await mutate('propose_dialogue_edits', operation='speaker', clip_ref=clip_ref, speaker_ref=renamed_ref)

            page = await get_page()
            await mutate('split_clip', clip_ref=page['dialogues'][0]['clip_ref'], time=2.0)
            page = await get_page()
            assert page['clip_count'] == 2
            await mutate('merge_next_clip', clip_ref=page['dialogues'][0]['clip_ref'])
            page = await get_page()
            assert page['clip_count'] == 1
            await mutate('set_clip_timing', clip_ref=page['dialogues'][0]['clip_ref'], start=1.25, end=3.75)

            # Error handling: INVALID_ARGUMENT and REVISION_CONFLICT
            bad = await session.call_tool('list_dialogues', {'limit': 0})
            assert bad.is_error and bad.structured_content['code'] == 'INVALID_ARGUMENT'

            cur = await get_page()
            conflict = await session.call_tool('propose_dialogue_edits', {
                'project_epoch': cur['project_epoch'],
                'expected_revision': cur['revision'] + 50,
                'operation': 'caption',
                'clip_ref': cur['dialogues'][0]['clip_ref'],
                'caption': 'Stale',
                'idempotency_key': 'gw-conflict',
            })
            assert conflict.is_error and conflict.structured_content['code'] == 'REVISION_CONFLICT'

    # Error handling: PERMISSION_DENIED on restricted session
    restricted_params = StdioServerParameters(command=sys.executable, args=[entry, '--session', restricted_ref])
    async with stdio_client(restricted_params) as (read, write):
        async with ClientSession(read, write, read_timeout_seconds=10) as session:
            await session.initialize()
            cur = (await session.call_tool('list_dialogues', {'limit': 1})).structured_content
            denied = await session.call_tool('create_character', {
                'project_epoch': cur['project_epoch'],
                'expected_revision': cur['revision'],
                'idempotency_key': 'gw-denied',
                'name': 'Blocked',
            })
            assert denied.is_error and denied.structured_content['code'] == 'PERMISSION_DENIED'

asyncio.run(main())
print(json.dumps({'ok': True}))
"""


def test_live_mcp_gateway_roundtrip_via_gateway_python(window):
    try:
        gateway_python = find_gateway_python(ROOT)
    except CommandError as exc:
        if exc.code == 'DEPENDENCY_MISSING':
            pytest.skip('Gateway Python environment (.venv-mcp) is not installed')
        raise

    win, app = window
    bridge = AgentBridge(win.agent_commands(), win)
    full_ticket = bridge.open_session(SCOPES, approval_mode='always')
    restricted_ticket = bridge.open_session({'read_project', 'edit_caption'}, approval_mode='always')

    full_ref = None
    restricted_ref = None
    try:
        full_ref = credentials.publish(full_ticket)
        restricted_ref = credentials.publish(restricted_ticket)

        # 1. Exercise scripts/mcp_server.py --session <ref> --check
        rc, stdout, stderr = _run_subprocess_pumping(
            app, [str(gateway_python), str(ENTRY), '--session', full_ref, '--check']
        )
        assert rc == 0, f'--check failed (rc={rc}): stdout={stdout!r}, stderr={stderr!r}'
        check_payload = json.loads(stdout.strip())
        assert check_payload['ok'] is True
        assert check_payload['tool_count'] == len(EXPECTED_TOOLS)
        assert check_payload['app_version']

        # 2. Exercise full stdio ClientSession roundtrip via gateway_python
        rc, stdout, stderr = _run_subprocess_pumping(
            app, [str(gateway_python), '-c', _GATEWAY_ROUNDTRIP_SCRIPT, str(ENTRY), full_ref, restricted_ref]
        )
        assert rc == 0, f'Gateway roundtrip failed (rc={rc}): stdout={stdout!r}, stderr={stderr!r}'
        assert json.loads(stdout.strip().splitlines()[-1]) == {'ok': True}

        pump(app, lambda: not bridge.connected_clients())
        assert len(win._state.active_dialogues()) == 1
        clip = win._state.dialogues[0]
        assert clip.caption == 'GW caption'
        assert win._state.speakers[clip.speaker_id].display_name == 'GW Renamed'
        assert clip.start == 1.25 and clip.end == 3.75
    finally:
        if full_ref is not None:
            try:
                credentials.remove(full_ref)
            except CommandError:
                pass
        if restricted_ref is not None:
            try:
                credentials.remove(restricted_ref)
            except CommandError:
                pass
        bridge.close()
