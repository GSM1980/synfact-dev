// SPDX-License-Identifier: GPL-3.0-or-later
import { test } from 'node:test'
import assert from 'node:assert/strict'
import { buildSmzBank, modInfoDirectory } from '../src/smz-bank.ts'

test('the mod-info directory: id and version NUL-padded, a zero record last; refused when one does not fit (smz.py mod_info_directory)', () => {
  const d = modInfoDirectory([['arp-st', '1.1'], ['lfo3-st', '1.0']])
  assert.equal(d.length, 3 * 40)
  assert.deepEqual([...d.subarray(0, 6)], [...new TextEncoder().encode('arp-st')])
  assert.ok(d.subarray(6, 24).every(b => b === 0))
  assert.deepEqual([...d.subarray(24, 27)], [...new TextEncoder().encode('1.1')])
  assert.ok(d.subarray(80).every(b => b === 0))
  assert.equal(modInfoDirectory(Array(48).fill(['a', '1'])).length, 49 * 40)   // core 2.6.1: 16 machine + 32 module folders
  for (const bad of [[['x'.repeat(24), '1']], [['a', '']], [['a', 'vé']], Array(49).fill(['a', '1']), []] as [string, string][][])
    assert.throws(() => modInfoDirectory(bad), /bank|does not fit|lists/)
})

const object = (names: string[], bytes: number) => ({
  sections: [{ name: '', size: 0, align: 1, data: new Uint8Array() }, { name: '.text', size: bytes, align: 2, data: new Uint8Array(bytes).fill(0x71), flags: 6 }],
  symbols: names.map((name, i) => ({ name, value: 2 * i, size: 16, bind: 1, section: 1 })), relocations: [] })
const word = (b: Uint8Array, at: number) => new DataView(b.buffer, b.byteOffset).getUint32(at)

test('AUDIO initializers (core 2.19): a zero-terminated list after the code, named by the state\'s first word; none changes nothing (smz.py build)', () => {
  const spec = { machines: [], modules: ['entry'], main: [object(['entry'], 16)], audio: [object(['first', 'second'], 18)], samplePool: false }
  const plain = buildSmzBank(spec), at = 48 + word(plain, 72), base = 0x4204f750
  assert.equal(word(plain, at + 16), 0)
  assert.deepEqual(buildSmzBank({ ...spec, audioInits: [] }), plain)
  const bank = buildSmzBank({ ...spec, audioInits: ['second', 'first'] }), size = word(bank, at + 8), list = word(bank, at + 16) - base
  assert.equal(list % 4, 0)
  assert.equal(size, list + 12)
  assert.deepEqual([0, 4, 8].map(i => word(bank, at + list + i)), [base + 402, base + 400, 0])
  assert.throws(() => buildSmzBank({ ...spec, audioInits: ['missing'] }), /AUDIO initializer/)
  const odd = object(['first'], 18); odd.symbols[0]!.value = 1
  assert.throws(() => buildSmzBank({ ...spec, audio: [odd], audioInits: ['first'] }), /AUDIO initializer/)
})
