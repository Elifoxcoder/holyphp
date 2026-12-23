<?php
declare(strict_types=1);

/**
 * HolyPHP Account, Progress & Cloud Projects API (SQLite + PDO).
 * Included by tools/playground-api/index.php.
 *
 * Routes:
 *   POST   /api/auth/register   { username, email, password }
 *   POST   /api/auth/login      { identifier, password }
 *   POST   /api/auth/logout
 *   GET    /api/auth/me
 *   GET    /api/progress
 *   POST   /api/progress        { chapters, exercises, quizzes, compiledOnce, achievements }
 *   GET    /api/projects
 *   POST   /api/projects        { id?, name, files }
 *   DELETE /api/projects?id=...
 */

const HPHP_SESSION_COOKIE = 'hphp_session';
const HPHP_SESSION_TTL    = 2592000; // 30 days
const HPHP_MAX_PROJECTS   = 20;
const HPHP_MAX_PROJ_BYTES = 131072;  // 128 KiB JSON

function hphp_account_db_path(): string
{
    $env = getenv('HPHP_ACCOUNT_DB');
    return ($env !== false && $env !== '') ? $env : '/var/lib/hphp-playground/accounts/accounts.sqlite';
}

function hphp_db(): PDO
{
    static $pdo = null;
    if ($pdo instanceof PDO) {
        return $pdo;
    }
    $path = hphp_account_db_path();
    $dir = dirname($path);
    if (!is_dir($dir)) {
        @mkdir($dir, 0700, true);
    }
    $pdo = new PDO('sqlite:' . $path, null, null, [
        PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION,
        PDO::ATTR_DEFAULT_FETCH_MODE => PDO::FETCH_ASSOC,
    ]);
    $pdo->exec('PRAGMA journal_mode = WAL;');
    $pdo->exec('PRAGMA busy_timeout = 3000;');
    $pdo->exec('PRAGMA foreign_keys = ON;');
    $pdo->exec('
        CREATE TABLE IF NOT EXISTS users (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            username TEXT NOT NULL UNIQUE COLLATE NOCASE,
            email TEXT NOT NULL UNIQUE COLLATE NOCASE,
            password_hash TEXT NOT NULL,
            created_at INTEGER NOT NULL
        );
        CREATE TABLE IF NOT EXISTS sessions (
            token TEXT PRIMARY KEY,
            user_id INTEGER NOT NULL,
            expires_at INTEGER NOT NULL,
            created_at INTEGER NOT NULL,
            FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
        );
        CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);
        CREATE TABLE IF NOT EXISTS progress (
            user_id INTEGER PRIMARY KEY,
            data_json TEXT NOT NULL,
            xp INTEGER NOT NULL DEFAULT 0,
            updated_at INTEGER NOT NULL,
            FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS projects (
            id TEXT PRIMARY KEY,
            user_id INTEGER NOT NULL,
            name TEXT NOT NULL,
            files_json TEXT NOT NULL,
            updated_at INTEGER NOT NULL,
            FOREIGN KEY (user_id) REFERENCES users(id) ON DELETE CASCADE
        );
        CREATE INDEX IF NOT EXISTS idx_projects_user ON projects(user_id);
    ');
    return $pdo;
}

function hphp_is_https(): bool
{
    if (!empty($_SERVER['HTTPS']) && strtolower((string) $_SERVER['HTTPS']) !== 'off') {
        return true;
    }
    return strtolower((string) ($_SERVER['HTTP_X_FORWARDED_PROTO'] ?? '')) === 'https';
}

function hphp_set_session_cookie(string $token, int $expiresAt): void
{
    setcookie(HPHP_SESSION_COOKIE, $token, [
        'expires'  => $expiresAt,
        'path'     => '/',
        'secure'   => hphp_is_https(),
        'httponly' => true,
        'samesite' => 'Lax',
    ]);
}

function hphp_clear_session_cookie(): void
{
    setcookie(HPHP_SESSION_COOKIE, '', [
        'expires'  => time() - 3600,
        'path'     => '/',
        'secure'   => hphp_is_https(),
        'httponly' => true,
        'samesite' => 'Lax',
    ]);
}

function hphp_current_user(): ?array
{
    $token = $_COOKIE[HPHP_SESSION_COOKIE] ?? '';
    if (!is_string($token) || !preg_match('/^[a-f0-9]{64}$/', $token)) {
        return null;
    }
    try {
        $pdo = hphp_db();
        $stmt = $pdo->prepare('
            SELECT u.id, u.username, u.email, u.created_at
            FROM sessions s
            JOIN users u ON u.id = s.user_id
            WHERE s.token = ? AND s.expires_at > ?
        ');
        $stmt->execute([$token, time()]);
        $row = $stmt->fetch();
        return $row ? [
            'id' => (int) $row['id'],
            'username' => (string) $row['username'],
            'email' => (string) $row['email'],
            'createdAt' => (int) $row['created_at'],
        ] : null;
    } catch (Throwable $e) {
        return null;
    }
}

function hphp_empty_progress(): array
{
    return [
        'chapters' => [],
        'exercises' => [],
        'quizzes' => new stdClass(),
        'compiledOnce' => false,
        'achievements' => new stdClass(),
    ];
}

function hphp_normalize_progress($raw): array
{
    $chapters = [];
    $exercises = [];
    $quizzes = [];
    $compiledOnce = false;
    $achievements = [];

    if (is_array($raw)) {
        if (isset($raw['chapters']) && is_array($raw['chapters'])) {
            foreach ($raw['chapters'] as $c) {
                $n = (int) $c;
                if ($n >= 1 && $n <= 14) {
                    $chapters[$n] = $n;
                }
            }
            ksort($chapters);
            $chapters = array_values($chapters);
        }
        if (isset($raw['exercises']) && is_array($raw['exercises'])) {
            $seen = [];
            foreach ($raw['exercises'] as $ex) {
                if (is_string($ex) && preg_match('/^[A-Za-z0-9_.:-]{1,64}$/', $ex)) {
                    $seen[$ex] = true;
                }
            }
            $exercises = array_keys($seen);
        }
        if (isset($raw['quizzes']) && is_array($raw['quizzes'])) {
            foreach ($raw['quizzes'] as $k => $v) {
                if (is_string($k) && preg_match('/^[A-Za-z0-9_.:-]{1,64}$/', $k) && is_array($v) && !empty($v['passed'])) {
                    $quizzes[$k] = [
                        'passed' => true,
                        'firstTry' => !empty($v['firstTry']),
                    ];
                }
            }
        }
        $compiledOnce = !empty($raw['compiledOnce']);
        if (isset($raw['achievements']) && is_array($raw['achievements'])) {
            foreach ($raw['achievements'] as $k => $v) {
                if (is_string($k) && preg_match('/^[a-z0-9_]{1,40}$/', $k) && is_string($v) && preg_match('/^\d{4}-\d{2}-\d{2}$/', $v)) {
                    $achievements[$k] = $v;
                }
            }
        }
    }

    return [
        'chapters' => $chapters,
        'exercises' => $exercises,
        'quizzes' => empty($quizzes) ? new stdClass() : $quizzes,
        'compiledOnce' => $compiledOnce,
        'achievements' => empty($achievements) ? new stdClass() : $achievements,
    ];
}

function hphp_merge_progress(array $a, array $b): array
{
    $qa = is_array($a['quizzes']) ? $a['quizzes'] : [];
    $qb = is_array($b['quizzes']) ? $b['quizzes'] : [];
    $quizzes = $qa;
    foreach ($qb as $k => $v) {
        if (!isset($quizzes[$k])) {
            $quizzes[$k] = $v;
        } else {
            $quizzes[$k]['firstTry'] = !empty($quizzes[$k]['firstTry']) || !empty($v['firstTry']);
        }
    }

    $aa = is_array($a['achievements']) ? $a['achievements'] : [];
    $ab = is_array($b['achievements']) ? $b['achievements'] : [];
    $achievements = $aa;
    foreach ($ab as $k => $v) {
        if (!isset($achievements[$k])) {
            $achievements[$k] = $v;
        }
    }

    $chapters = array_values(array_unique(array_merge($a['chapters'], $b['chapters'])));
    sort($chapters);
    $exercises = array_values(array_unique(array_merge($a['exercises'], $b['exercises'])));

    return [
        'chapters' => $chapters,
        'exercises' => $exercises,
        'quizzes' => empty($quizzes) ? new stdClass() : $quizzes,
        'compiledOnce' => !empty($a['compiledOnce']) || !empty($b['compiledOnce']),
        'achievements' => empty($achievements) ? new stdClass() : $achievements,
    ];
}

function hphp_compute_xp(array $p): int
{
    $qCount = is_array($p['quizzes']) ? count($p['quizzes']) : 0;
    return (count($p['chapters']) * 20) + ($qCount * 10) + (count($p['exercises']) * 5);
}

function hphp_load_progress(int $userId): array
{
    $pdo = hphp_db();
    $stmt = $pdo->prepare('SELECT data_json FROM progress WHERE user_id = ?');
    $stmt->execute([$userId]);
    $row = $stmt->fetch();
    if (!$row) {
        return hphp_empty_progress();
    }
    $decoded = json_decode((string) $row['data_json'], true);
    return hphp_normalize_progress($decoded);
}

function hphp_save_progress(int $userId, array $incoming): array
{
    $existing = hphp_load_progress($userId);
    $merged = hphp_merge_progress($existing, hphp_normalize_progress($incoming));
    $xp = hphp_compute_xp($merged);
    $json = json_encode($merged, JSON_UNESCAPED_SLASHES);
    $pdo = hphp_db();
    $stmt = $pdo->prepare('
        INSERT INTO progress (user_id, data_json, xp, updated_at)
        VALUES (?, ?, ?, ?)
        ON CONFLICT(user_id) DO UPDATE SET data_json = excluded.data_json, xp = excluded.xp, updated_at = excluded.updated_at
    ');
    $stmt->execute([$userId, $json, $xp, time()]);
    return $merged;
}

function hphp_json_body(): array
{
    $raw = file_get_contents('php://input');
    $data = json_decode($raw === false ? '' : $raw, true);
    return is_array($data) ? $data : [];
}

function hphp_respond(array $body, int $status = 200): void
{
    http_response_code($status);
    echo json_encode($body, JSON_UNESCAPED_SLASHES);
    exit;
}

/**
 * Handles /api/auth/*, /api/progress, and /api/projects.
 * Returns true if the request was handled (actually exits), false otherwise.
 */
function hphp_handle_account_routes(string $path, string $method, string $ip): bool
{
    $isAccount = str_starts_with($path, '/api/auth/')
        || $path === '/api/progress'
        || $path === '/api/projects';
    if (!$isAccount) {
        return false;
    }

    if (str_starts_with($path, '/api/auth/') && $path !== '/api/auth/me') {
        if (!rate_ok($ip . '|auth', 25)) {
            hphp_respond(['success' => false, 'error' => 'Too many authentication attempts — wait a minute.'], 429);
        }
    }

    if ($path === '/api/auth/me' && $method === 'GET') {
        $user = hphp_current_user();
        if ($user === null) {
            hphp_respond(['authenticated' => false, 'user' => null, 'progress' => null]);
        }
        hphp_respond([
            'authenticated' => true,
            'user' => $user,
            'progress' => hphp_load_progress($user['id']),
        ]);
    }

    if ($path === '/api/auth/register' && $method === 'POST') {
        $body = hphp_json_body();
        $username = trim((string) ($body['username'] ?? ''));
        $email = strtolower(trim((string) ($body['email'] ?? '')));
        $password = (string) ($body['password'] ?? '');

        if (!preg_match('/^[A-Za-z0-9_-]{3,24}$/', $username)) {
            hphp_respond(['success' => false, 'error' => 'Username must be 3–24 characters (letters, numbers, _ or -).'], 400);
        }
        if (!filter_var($email, FILTER_VALIDATE_EMAIL) || strlen($email) > 160) {
            hphp_respond(['success' => false, 'error' => 'Please enter a valid email address.'], 400);
        }
        if (strlen($password) < 8 || strlen($password) > 200) {
            hphp_respond(['success' => false, 'error' => 'Password must be between 8 and 200 characters.'], 400);
        }

        $pdo = hphp_db();
        $dup = $pdo->prepare('SELECT 1 FROM users WHERE username = ? OR email = ? LIMIT 1');
        $dup->execute([$username, $email]);
        if ($dup->fetch()) {
            hphp_respond(['success' => false, 'error' => 'That username or email is already registered.'], 409);
        }

        $now = time();
        $hash = password_hash($password, PASSWORD_DEFAULT);
        $ins = $pdo->prepare('INSERT INTO users (username, email, password_hash, created_at) VALUES (?, ?, ?, ?)');
        $ins->execute([$username, $email, $hash, $now]);
        $userId = (int) $pdo->lastInsertId();

        $token = bin2hex(random_bytes(32));
        $exp = $now + HPHP_SESSION_TTL;
        $pdo->prepare('INSERT INTO sessions (token, user_id, expires_at, created_at) VALUES (?, ?, ?, ?)')
            ->execute([$token, $userId, $exp, $now]);
        hphp_set_session_cookie($token, $exp);

        hphp_respond([
            'success' => true,
            'user' => ['id' => $userId, 'username' => $username, 'email' => $email, 'createdAt' => $now],
            'progress' => hphp_empty_progress(),
        ], 201);
    }

    if ($path === '/api/auth/login' && $method === 'POST') {
        $body = hphp_json_body();
        $identifier = trim((string) ($body['identifier'] ?? ($body['email'] ?? '')));
        $password = (string) ($body['password'] ?? '');
        if ($identifier === '' || $password === '') {
            hphp_respond(['success' => false, 'error' => 'Enter your email/username and password.'], 400);
        }

        $pdo = hphp_db();
        $stmt = $pdo->prepare('SELECT id, username, email, password_hash, created_at FROM users WHERE email = ? OR username = ? LIMIT 1');
        $stmt->execute([$identifier, $identifier]);
        $row = $stmt->fetch();
        if (!$row || !password_verify($password, (string) $row['password_hash'])) {
            hphp_respond(['success' => false, 'error' => 'Invalid username/email or password.'], 401);
        }

        $now = time();
        $userId = (int) $row['id'];
        $token = bin2hex(random_bytes(32));
        $exp = $now + HPHP_SESSION_TTL;
        $pdo->prepare('DELETE FROM sessions WHERE expires_at < ?')->execute([$now]);
        $pdo->prepare('INSERT INTO sessions (token, user_id, expires_at, created_at) VALUES (?, ?, ?, ?)')
            ->execute([$token, $userId, $exp, $now]);
        hphp_set_session_cookie($token, $exp);

        hphp_respond([
            'success' => true,
            'user' => [
                'id' => $userId,
                'username' => (string) $row['username'],
                'email' => (string) $row['email'],
                'createdAt' => (int) $row['created_at'],
            ],
            'progress' => hphp_load_progress($userId),
        ]);
    }

    if ($path === '/api/auth/logout' && $method === 'POST') {
        $token = $_COOKIE[HPHP_SESSION_COOKIE] ?? '';
        if (is_string($token) && $token !== '') {
            try {
                hphp_db()->prepare('DELETE FROM sessions WHERE token = ?')->execute([$token]);
            } catch (Throwable $e) {}
        }
        hphp_clear_session_cookie();
        hphp_respond(['success' => true]);
    }

    if ($path === '/api/progress') {
        $user = hphp_current_user();
        if ($user === null) {
            hphp_respond(['success' => false, 'authRequired' => true, 'error' => 'Sign in required.'], 401);
        }
        if ($method === 'GET') {
            $p = hphp_load_progress($user['id']);
            hphp_respond(['success' => true, 'progress' => $p, 'xp' => hphp_compute_xp($p)]);
        }
        if ($method === 'POST') {
            $merged = hphp_save_progress($user['id'], hphp_json_body());
            hphp_respond(['success' => true, 'progress' => $merged, 'xp' => hphp_compute_xp($merged)]);
        }
        hphp_respond(['success' => false, 'error' => 'Method not allowed.'], 405);
    }

    if ($path === '/api/projects') {
        $user = hphp_current_user();
        if ($user === null) {
            hphp_respond(['success' => false, 'authRequired' => true, 'error' => 'Sign in required.'], 401);
        }
        $pdo = hphp_db();

        if ($method === 'GET') {
            $stmt = $pdo->prepare('SELECT id, name, files_json, updated_at FROM projects WHERE user_id = ? ORDER BY updated_at DESC');
            $stmt->execute([$user['id']]);
            $list = [];
            foreach ($stmt->fetchAll() as $row) {
                $files = json_decode((string) $row['files_json'], true);
                $list[] = [
                    'id' => (string) $row['id'],
                    'name' => (string) $row['name'],
                    'files' => is_array($files) ? $files : [],
                    'updatedAt' => (int) $row['updated_at'],
                ];
            }
            hphp_respond(['success' => true, 'projects' => $list]);
        }

        if ($method === 'POST') {
            $body = hphp_json_body();
            $id = trim((string) ($body['id'] ?? ''));
            if ($id === '' || !preg_match('/^[A-Za-z0-9_-]{1,48}$/', $id)) {
                $id = 'proj_' . bin2hex(random_bytes(8));
            }
            $name = trim((string) ($body['name'] ?? 'Untitled project'));
            $name = substr($name !== '' ? $name : 'Untitled project', 0, 64);
            $rawFiles = $body['files'] ?? null;
            if (!is_array($rawFiles) || empty($rawFiles)) {
                hphp_respond(['success' => false, 'error' => 'Project must include at least one file.'], 400);
            }
            $files = [];
            foreach ($rawFiles as $fname => $content) {
                if (!is_string($fname) || !is_string($content)) {
                    continue;
                }
                $base = basename($fname);
                if (!preg_match('/^[A-Za-z0-9_.-]{1,64}\.hphp$/', $base)) {
                    continue;
                }
                $files[$base] = $content;
            }
            if (empty($files)) {
                hphp_respond(['success' => false, 'error' => 'No valid .hphp files supplied.'], 400);
            }
            $json = json_encode($files, JSON_UNESCAPED_SLASHES);
            if ($json === false || strlen($json) > HPHP_MAX_PROJ_BYTES) {
                hphp_respond(['success' => false, 'error' => 'Project exceeds 128 KiB limit.'], 400);
            }

            $chk = $pdo->prepare('SELECT user_id FROM projects WHERE id = ?');
            $chk->execute([$id]);
            $owner = $chk->fetch();
            if ($owner && (int) $owner['user_id'] !== $user['id']) {
                hphp_respond(['success' => false, 'error' => 'Project ID already in use.'], 403);
            }
            if (!$owner) {
                $cnt = $pdo->prepare('SELECT COUNT(*) AS c FROM projects WHERE user_id = ?');
                $cnt->execute([$user['id']]);
                if ((int) ($cnt->fetch()['c'] ?? 0) >= HPHP_MAX_PROJECTS) {
                    hphp_respond(['success' => false, 'error' => 'Maximum of 20 saved projects reached.'], 400);
                }
            }

            $now = time();
            $pdo->prepare('
                INSERT INTO projects (id, user_id, name, files_json, updated_at)
                VALUES (?, ?, ?, ?, ?)
                ON CONFLICT(id) DO UPDATE SET name = excluded.name, files_json = excluded.files_json, updated_at = excluded.updated_at
            ')->execute([$id, $user['id'], $name, $json, $now]);
            hphp_respond([
                'success' => true,
                'project' => ['id' => $id, 'name' => $name, 'files' => $files, 'updatedAt' => $now],
            ]);
        }

        if ($method === 'DELETE') {
            $id = (string) ($_GET['id'] ?? '');
            $pdo->prepare('DELETE FROM projects WHERE id = ? AND user_id = ?')->execute([$id, $user['id']]);
            hphp_respond(['success' => true]);
        }

        hphp_respond(['success' => false, 'error' => 'Method not allowed.'], 405);
    }

    hphp_respond(['success' => false, 'error' => 'Not found.'], 404);
}
