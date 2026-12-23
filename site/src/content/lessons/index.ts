import type { Lesson } from './types';
import { unit01 } from './unit01';
import { unit02 } from './unit02';
import { unit03 } from './unit03';
import { unit04 } from './unit04';
import { unit05 } from './unit05';
import { unit06 } from './unit06';

export const ALL_LESSONS: Lesson[] = [
  ...unit01,
  ...unit02,
  ...unit03,
  ...unit04,
  ...unit05,
  ...unit06,
];

export interface UnitGroup {
  unitNum: number;
  unitSlug: string;
  unitTitle: string;
  unitSummary: string;
  lessons: Lesson[];
}

export const ALL_UNITS: UnitGroup[] = [unit01, unit02, unit03, unit04, unit05, unit06].map((list) => ({
  unitNum: list[0].unitNum,
  unitSlug: list[0].unitSlug,
  unitTitle: list[0].unitTitle,
  unitSummary: list[0].unitSummary,
  lessons: list,
}));

export const LESSON_SEARCH_LINKS = ALL_LESSONS.map((l) => ({
  title: `${String(l.unitNum).padStart(2, '0')}.${String(l.lessonNum).padStart(2, '0')} ${l.title}`,
  subtitle: `${l.unitTitle} · ${l.summary}`,
  href: `/learn/${l.unitSlug}/${l.slug}/`,
}));
