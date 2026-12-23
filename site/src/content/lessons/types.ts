export interface LessonExplanation {
  heading: string;
  paragraphs: string[];
  bullets?: string[];
  codeNote?: string;
}

export interface LessonExercise {
  id: string;
  filename: string;
  goal: string;
  starterCode: string;
  solutionCode: string;
  expectedOutput: string;
  sampleOutput: string;
  hint: string;
  readonly?: boolean;
}

export interface LessonQuiz {
  id: string;
  question: string;
  options: string[];
  answer: number;
  explanation: string;
}

export interface Lesson {
  unitSlug: string;
  unitNum: number;
  unitTitle: string;
  unitSummary: string;
  slug: string;
  lessonNum: number;
  title: string;
  summary: string;
  duration: string;
  visualizer?: 'compilation-pipeline' | 'ownership-move' | 'borrow-checker';
  explanation: LessonExplanation[];
  comparisons?: {
    holyphp: string;
    python?: string;
    php?: string;
    note: string;
  };
  exercise: LessonExercise;
  quiz?: LessonQuiz;
}
