export interface LessonCodeExample {
  code: string;
  caption?: string;
  output?: string;
  tryable?: boolean;
}

export interface LessonCallout {
  kind: 'why' | 'tip' | 'watch-out';
  title: string;
  body: string;
}

export interface LessonExplanation {
  heading: string;
  paragraphs: string[];
  bullets?: string[];
  codeExample?: LessonCodeExample;
  codeNote?: string;
  callout?: LessonCallout;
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
  whyItMatters: string;
  duration: string;
  isMiniApp?: boolean;
  miniAppSteps?: string[];
  solutionWalkthrough?: string[];
  visualizer?: 'compilation-pipeline' | 'ownership-move' | 'borrow-checker';
  explanation: LessonExplanation[];
  exercise: LessonExercise;
  quiz?: LessonQuiz;
}
