<?php
declare(strict_types=1);

/**
 * Local development router for php -S 127.0.0.1:8787 scripts/dev-server.php.
 * Serves static files from docs/ and forwards /api/* to tools/playground-api/index.php.
 * NOT deployed to production.
 */

$uri = parse_url($_SERVER['REQUEST_URI'] ?? '/', PHP_URL_PATH) ?? '/';
if (str_starts_with($uri, '/api/')) {
    if (str_starts_with($uri, '/api/live/')) {
        header('Content-Type: application/json; charset=utf-8');
        http_response_code(501);
        echo json_encode(['success' => false, 'liveUnavailable' => true, 'error' => 'Live PTY runner not active in local PHP dev server; falling back to /api/run.']);
        return true;
    }
    if ($uri === '/api/registry/packages.json') {
        header('Content-Type: application/json; charset=utf-8');
        echo '[]';
        return true;
    }
    require __DIR__ . '/../tools/playground-api/index.php';
    return true;
}

$docsDir = realpath(__DIR__ . '/../docs');
$clean = rawurldecode($uri);
if ($clean === '/' || $clean === '') {
    $clean = '/index.html';
}
$target = $docsDir . $clean;
if (is_dir($target)) {
    if (!str_ends_with($clean, '/') && is_file($target . '/index.html')) {
        header('Location: ' . $clean . '/' . (isset($_SERVER['QUERY_STRING']) && $_SERVER['QUERY_STRING'] !== '' ? '?' . $_SERVER['QUERY_STRING'] : ''), true, 301);
        return true;
    }
    $target = rtrim($target, '/') . '/index.html';
}
$real = realpath($target);
if ($real !== false && str_starts_with($real, $docsDir) && is_file($real)) {
    $ext = strtolower(pathinfo($real, PATHINFO_EXTENSION));
    $types = [
        'html' => 'text/html; charset=utf-8',
        'css'  => 'text/css; charset=utf-8',
        'js'   => 'application/javascript; charset=utf-8',
        'mjs'  => 'application/javascript; charset=utf-8',
        'json' => 'application/json; charset=utf-8',
        'svg'  => 'image/svg+xml',
        'ico'  => 'image/x-icon',
        'png'  => 'image/png',
        'xml'  => 'application/xml',
        'txt'  => 'text/plain; charset=utf-8',
    ];
    header('Content-Type: ' . ($types[$ext] ?? 'application/octet-stream'));
    readfile($real);
    return true;
}

http_response_code(404);
header('Content-Type: text/plain; charset=utf-8');
echo 'Not found: ' . $uri;
return true;
