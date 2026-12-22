import unittest
from visible_text import controls, audit, Series, scripts, tables, group_of, coverage


class Coverage(unittest.TestCase):
    def test_opcodes(self):
        db = Series()
        a = bytes.fromhex('a204000004000000000082a082a2000a')
        b = bytes.fromhex('a2040000040000000000414200000000')
        scripts(db,'S/00.',a,b)
        scripts(db,'SB.',a,b)
        self.assertEqual(len(db.rows),1)
        self.assertEqual(db.sources['S/00.@0x0'],(4,b'AB'))
        doc = bytes.fromhex('cb00500050000400000082a082a2000a')
        scripts(db,'S/01.',doc,doc)
        scripts(db,'S/02.',b'\xce'+a[1:],b)
        self.assertEqual({x['category'] for x in db.rows.values()},{'documents','reward-retry','narration'})

    def test_cbce_variants(self):
        db = Series()
        doc = b'\xcb\x00\x00\x00\x00\x00\x04\x00\x00\x00ABCD\x00\n'
        en = b'\xcb\x00\x00\x00\x00\x00\x04\x00\x00\x00WXYZ\x00\n'
        scripts(db,'S/01.',doc,en)
        row = next(iter(db.rows.values()))
        self.assertEqual((row['category'], row['unit']), ('documents', 'page'))
        self.assertEqual(db.variants[row['id']], {(4, b'WXYZ')})
        ce = b'\xce\x00\x00\x00\x03\x00\x00\x00\x00\x00\x0eE1\x00\n'
        ce_en = b'\xce\x00\x00\x00\x03\x00\x00\x00\x00\x00$1\x00\n'
        scripts(db,'S/00.',ce,ce_en)
        row = next(r for r in db.rows.values() if r['category'] == 'reward-retry')
        self.assertEqual(row['unit'], 'prompt')
        self.assertEqual(db.variants[row['id']], {(3, b'$1')})

    def test_dictionary(self):
        self.assertEqual(controls(b'\x10\x0f\x15\n\x14\x0c\x0f'), b'???\x0f')

    def test_alias(self):
        s = Series()
        for addr in ['S/00.@0', 'SB.@0', 'SB.@0']:
            s.add('a', 'script', addr, 'intro', 'one')
        self.assertEqual(len(s.rows), 1)
        self.assertEqual(len(s.rows['a']['locations']), 2)
        s.add('a', 'script', 'S/01.@4', 'other', 'two')
        self.assertEqual(len(s.variants['a']), 2)

    def test_layout(self):
        widths = [5]*224
        self.assertIn('width', audit('W'*50+'{name}', b'\x0f', 80, widths, {})[0])
        self.assertIn('name', audit('Ana', b'\x0f', 40, widths, {})[0])
        self.assertIn('cursor', audit('Sim', b'\x0c\x08Yes', 20, widths, {})[0])
        self.assertIn('glyph', audit('Não', b'No', 20, widths, {})[0])
        self.assertIn('capacity', audit('Sim', b'Yes', 3, widths, {})[0])
        self.assertFalse(audit('Sim', b'\x10\x0f', 4, widths, {})[0])
        # Static CB/CE package entries keep the game's control tokens as bytes.
        self.assertFalse(audit('At\x0f', b'At\x0f', 40, widths, {})[0])
        self.assertFalse(audit('Ganho: \x0e libras', b'Gain: \x0e', 40, widths, {})[0])
        self.assertIn('value', audit('Ganho: \x0e', b'Gain', 40, widths, {})[0])
        self.assertIn('name', audit('At\x0f', b'At', 40, widths, {})[0])

    def test_weapon_skill_tables(self):
        db = Series()
        stride = 210
        def cell(text, width):
            raw = text.encode('cp932') if isinstance(text, str) else text
            return raw + b'\0' * (width - len(raw))
        header = cell('名前', stride)
        jp = header + cell('テスト', 20) + cell('説明', 64) + b'\0' * 126
        en = header + cell('Test', 20) + cell('Desc', 64) + b'\0' * 126
        self.assertTrue(tables(db, 'BTL/D/W_TEST.DAT', jp, en))
        rows = list(db.rows.values())
        self.assertEqual({r['category'] for r in rows}, {'skill-name', 'skill-help'})
        self.assertTrue(all(group_of(r['category']) == 'itens-habilidades' for r in rows))
        self.assertEqual({loc.split('@')[1] for r in rows for loc in r['locations']},
                         {'0xd2', '0xe6'})

    def test_groups(self):
        self.assertEqual(group_of('dialogue'), 'dialogos')
        self.assertEqual(group_of('exe-menu/loja'), 'menus-ui')
        self.assertEqual(group_of('skill-help'), 'itens-habilidades')
        self.assertEqual(group_of('graphics'), 'imagens-cenas')
        self.assertEqual(group_of('desconhecida'), 'outros')

    def test_coverage_union(self):
        db = Series()
        for key, cat, runtimes in [('a', 'dialogue', [True, False]),
                                   ('b', 'dialogue', [False, False]),
                                   ('c', 'graphics', [True, True])]:
            row = db.rows.setdefault(key, dict(id=key, category=cat, unit='text',
                                               locations={'x': 's'}, tested=[]))
            row['packages'] = {n: {'runtime': r, 'warnings': []} for n, r in zip(('work','play'), runtimes)}
        db.rows['b']['packages']['work']['warnings'] = ['conflict']
        cov = coverage(db)
        d = cov['groups']['dialogos']
        self.assertEqual((d['ids'], d['translated_ids'], d['conflict_ids']), (2, 1, 1))
        self.assertEqual(cov['overall_text']['ids'], 2)
        self.assertEqual(cov['overall_text']['translated_ids'], 1)
        self.assertEqual(cov['overall_text']['percent'], 50.0)
        self.assertEqual(cov['groups']['imagens-cenas']['percent'], 100.0)
